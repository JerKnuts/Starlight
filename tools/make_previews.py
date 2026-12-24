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
# Average frame rates of five benchmark runs (2026-12-17, 0.48.x), burned into the pictures as "about N fps" and the gain or loss
# against everything on (Ultra). Read from each run's results.csv.
import csv, re
_rows = []
for _t in ("22.01.00", "22.11.04", "22.20.46", "22.34.05", "22.42.15"):  # Ryujin, Neon Core, Astral, Lodge, Seaweed Farm
    _d = os.path.join(LOGS, "Bench 2026-12-17 " + _t)
    _r = {r["picture"]: float(r["fps"]) for r in csv.DictReader(open(os.path.join(_d, "results.csv"), encoding="utf-8"))}
    _rows.append(_r)
def bench_fps(picture):
    return sum(r[picture] for r in _rows) / len(_rows)
ULTRA_FPS = (bench_fps("Ray tracing on") + bench_fps("Ray tracing on (end)")) / 2
FPS = {"low": bench_fps("Quality Low"), "medium": bench_fps("Quality Medium"), "high": bench_fps("Quality High"), "ultra": ULTRA_FPS}
# schema key -> the benchmark picture with that effect off
OFF_SHOT = {"rayTracing": "Ray tracing off", "reflections": "Reflections off", "bounceLight": "Bounce lighting off",
            "rtLamps": "RT lamps off", "sunShadows": "Sun shadows off", "glassReflections": "Glass reflections off",
            "rayReconstruction": "Ray Reconstruction off", "glassRefraction": "Glass refraction off", "waterReflections": "Water reflections off"}
# 0.46.3: five levels (l1..l5); the benchmark names level 1 "Less" and level 5 "Maximum" in its pictures
AMOUNT_SHOT = {"l1": "Reflection amount Less", "l2": "Reflection amount level 2", "l3": "Reflection amount level 3",
               "l4": "Reflection amount level 4", "l5": "Reflection amount Maximum"}

def caption_for(key, value):
    if key == "ambientOcclusion":
        return "On" if value == "true" else "Off"
    if key == "quality":
        return "%s - about %d fps" % (value.capitalize(), round(FPS[value]))
    if key == "reflectionAmount":
        return "Level %s%s" % (value[1:], " (default)" if value == "l3" else "")
    if value == "false":
        gain = bench_fps(OFF_SHOT[key]) - ULTRA_FPS
        return "Off - about %d fps (%s%d fps)" % (round(bench_fps(OFF_SHOT[key])), "+" if gain >= 0 else "-", abs(round(gain)))
    return "On - about %d fps" % round(ULTRA_FPS)

# Benchmark runs of 2026-12-16 (0.46.2), 2560x1440, Frame Generation off, one folder per place
def _run(n):
    return os.path.basename(next(x for x in glob.glob(os.path.join(LOGS, "Bench 2026-12-16 2* - Run %d *" % n)) if os.path.basename(x)[6:] >= "2026-12-16 20"))
RUNS = {"astral": _run(1), "ryujin": _run(3), "jemison": _run(7), "lodge": _run(8), "seaweed": _run(9), "eye": _run(10)}
LABELS = {"astral": "Astral Lounge", "ryujin": "Ryujin Lobby", "seaweed": "Seaweed Farm", "eye": "The Eye", "lodge": "The Lodge",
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
    "glassRefraction": ("refraction", [place("ryujin", "Ryujin Lobby - through the glass", "@refraction", (0.47, 0.5, 1.0)),
                                       place("eye", "The Eye - tunnel glass", "@refraction", (0.55, 0.5, 1.0))]),
    # 0.64.2: the owner's own pairs; no AO step in the runs above, so the captions carry no frame rate
    "ambientOcclusion": ("ao", [place("benches", "New Atlantis - benches", "@ao", (0.40, 0.62, 0.62)),
                                place("ship", "Ship engineering", "@ao", (0.68, 0.60, 0.60)),
                                place("boxes", "Storage boxes", "@ao", (0.54, 0.54, 0.65))]),
    "waterReflections": ("water", [place("night", "Water at night", "@water", (0.5, 0.55, 1.0))]),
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
    "amount_l1": "Reflection amount Less",
    "amount_l2": "Reflection amount level 2",
    "amount_l3": "Reflection amount level 3",
    "amount_l4": "Reflection amount level 4",
    "amount_l5": "Reflection amount Maximum",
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
    "quality_ultra": "Quality Ultra",
}
# schema value -> the end of the shot's file name
VALUES = {"quality": ["low", "medium", "high", "ultra"], "reflectionAmount": ["l1", "l2", "l3", "l4", "l5"]}


# 0.46.5 (owner): a performance-impact badge (top left) on the pictures of the settings that cost frame rate, from the ten-place
# benchmark at Ultra: High = 15 fps or more, Medium = 5-12 fps (about +23-29% when off), Low = 3 fps or less.
IMPACT = {"rayTracing": "High", "reflections": "Medium", "bounceLight": "Medium", "rtLamps": "Medium", "sunShadows": "Low",
          "glassReflections": "Low", "rayReconstruction": "Low", "ambientOcclusion": "Low", "glassRefraction": "Low", "waterReflections": "Low"}
IMPACT_COLOUR = {"Low": (34, 139, 34), "Medium": (214, 140, 0), "High": (190, 40, 40)}


EXTERNAL = {"@refraction": "Glass refraction", "@water": "Water reflections", "@ao": "Ambient Occlusion"}


def make(shot, run, crop, caption, impact=None):
    if run in EXTERNAL:  # 0.46.6: the owner's own pictures, "Nexus Images/<folder>/<shot>.png" (2000x837)
        path = os.path.join(R, "Nexus Images", EXTERNAL[run], shot + ".png")
    else:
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
    if impact:
        s = ow / 1280
        font = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", round(40 * s))
        d = ImageDraw.Draw(im)
        text = "Performance impact: " + impact
        r = d.textbbox((0, 0), text, font=font)[2]
        d.rectangle([24 * s, 24 * s, 60 * s + r, 24 * s + 66 * s], fill=IMPACT_COLOUR[impact])
        d.text((42 * s, 30 * s), text, font=font, fill=(255, 255, 255))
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
            pic = make(name + "_" + suffix + ("_" + pkey if run in EXTERNAL else ""), run, crop, caption, IMPACT.get(key))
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
