# Builds the performance charts for the Nexus page from the ten benchmark runs ("Bench ... - Run N <Place>" folders in
# Documents\My Games\Starfield\SFSE\Logs\Starlight Logs). Writes PNGs to "Nexus Images\Performance".
#   py -3 tools/make_charts.py [first folder date, default "2026-12-15 12"] [--all]
# 0.44.9 (owner): only chart 01 (average frame rate by quality level) is made, from the runs whose folder date is on or after the one given;
# --all makes the other nine as well.
import csv, glob, os, re, sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MultipleLocator

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOGS = os.path.expanduser("~/Documents/My Games/Starfield/SFSE/Logs/Starlight Logs")
OUT = os.path.join(R, "Nexus Images", "Performance")
os.makedirs(OUT, exist_ok=True)

SURF, INK, INK2, GRID = "#191919", "#efefef", "#9c9c9c", "#2e2e2e"
BLUE, ORANGE, AQUA, YELLOW, MAGENTA, GREY = "#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b", "#6b6b6b"
SEQ = ["#1d3f66", "#2a65a3", "#338ced", "#8fc3f6"]  # one hue, dark to light: Low, Medium, High, Ultra
SUB = "RTX 5080, 2560x1440, DLSS Quality, Frame Generation off. Average of 10 places."
plt.rcParams.update({"font.family": "DejaVu Sans", "figure.facecolor": SURF, "axes.facecolor": SURF, "savefig.facecolor": SURF,
                     "text.color": INK, "axes.labelcolor": INK2, "xtick.color": INK2, "ytick.color": INK2,
                     "axes.edgecolor": GRID, "font.size": 13})

runs = {}
START = next((a for a in sys.argv[1:] if not a.startswith("--")), "2026-12-15 12")
for d in sorted(x for x in glob.glob(LOGS + "/Bench 20* - Run *") if os.path.basename(x)[6:] >= START):
    m = re.search(r" - Run (\d+) (.*)$", d)
    rows = {r["picture"]: r for r in csv.DictReader(open(d + "/results.csv", encoding="utf-8"))}
    runs[m.group(2)] = rows
places = list(runs)
SUB = SUB.replace("Average of 10 places.", "Average of %d places." % len(places))
f = lambda p, k, col="fps": float(runs[p][k][col])
ultra = {p: (f(p, "Ray tracing on") + f(p, "Ray tracing on (end)")) / 2 for p in places}
off = {p: f(p, "Ray tracing off") for p in places}
lvl = {p: {"Low": f(p, "Quality Low"), "Medium": f(p, "Quality Medium"), "High": f(p, "Quality High"), "Ultra": ultra[p], "Insane": f(p, "Quality Insane")} for p in places}
avg = lambda d: sum(d.values()) / len(d)
LEVELS = ["Low", "Medium", "High", "Ultra", "Insane"]
lavg = {k: sum(lvl[p][k] for p in places) / len(places) for k in LEVELS}
oavg = avg(off)


def frame(title, sub=SUB, h=7.2):
    fig, ax = plt.subplots(figsize=(12.8, h), dpi=150)
    fig.subplots_adjust(left=0.2, right=0.96, top=0.82, bottom=0.12)
    fig.text(0.04, 0.93, title, fontsize=22, fontweight="bold", color=INK)
    fig.text(0.04, 0.875, sub, fontsize=12.5, color=INK2)
    for s in ("top", "right", "left"):
        ax.spines[s].set_visible(False)
    ax.tick_params(length=0)
    return fig, ax


def save(fig, name):
    fig.savefig(os.path.join(OUT, name + ".png"))
    plt.close(fig)


def hbar_labels(ax, bars, fmt="%.0f", pad=1.0, color=INK):
    for b in bars:
        ax.text(b.get_width() + pad, b.get_y() + b.get_height() / 2, fmt % b.get_width(), va="center", color=color, fontsize=13)


def style_x(ax, step=20, unit="fps"):
    ax.xaxis.set_major_locator(MultipleLocator(step))
    ax.grid(axis="x", color=GRID, lw=1)
    ax.set_axisbelow(True)
    ax.set_xlabel(unit)


# 1. Average by quality level
fig, ax = frame("Average frame rate by quality level")
names = ["Ray tracing off"] + LEVELS
vals = [oavg] + [lavg[k] for k in LEVELS]
cols = [GREY, SEQ[0], SEQ[1], SEQ[2], SEQ[3], ORANGE]
y = list(range(len(names)))[::-1]
bars = ax.barh(y, vals, color=cols, height=0.62)
ax.set_yticks(y, names, fontsize=14)
hbar_labels(ax, bars, "%.0f fps")
style_x(ax, 20)
ax.set_xlim(0, 125)
save(fig, "01 Average fps by quality level")
if "--all" not in sys.argv:
    print("chart 01 written from", len(places), "places:", ", ".join(places))
    sys.exit(0)

# 2. Every place, RT off vs Ultra
order = sorted(places, key=lambda p: ultra[p])
fig, ax = frame("Ray tracing off vs Ultra, in every place", "Ultra = everything on, Maximum reflections. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order)))
h = 0.36
b1 = ax.barh([i + h / 2 for i in y], [off[p] for p in order], height=h - 0.04, color=GREY, label="Ray tracing off")
b2 = ax.barh([i - h / 2 for i in y], [ultra[p] for p in order], height=h - 0.04, color=BLUE, label="Ultra")
ax.set_yticks(y, order, fontsize=13)
hbar_labels(ax, b1, "%.0f", color=INK2)
hbar_labels(ax, b2, "%.0f")
style_x(ax, 20)
ax.set_xlim(0, 150)
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=13)
save(fig, "02 Every place, off vs Ultra")

# 3. Quality levels across places
fig, ax = frame("Every quality level, in every place", "Insane is left out so the others stay readable (it runs at 10 to 31 fps). " + SUB.split(". ")[0] + ".", h=8.6)
order3 = sorted(places, key=lambda p: lvl[p]["Ultra"])
y = list(range(len(order3)))
for li, k in enumerate(["Low", "Medium", "High", "Ultra"]):
    ax.scatter([lvl[p][k] for p in order3], y, s=130, color=SEQ[li], edgecolor=SURF, linewidth=2, label=k, zorder=3)
for i, p in enumerate(order3):
    ax.plot([lvl[p]["Ultra"], lvl[p]["Low"]], [i, i], color=GRID, lw=3, zorder=1)
ax.set_yticks(y, order3, fontsize=13)
style_x(ax, 10)
ax.set_xlim(20, 95)
fig.subplots_adjust(bottom=0.17)
ax.legend(loc="upper center", frameon=False, labelcolor=INK, fontsize=13, ncol=4, bbox_to_anchor=(0.5, -0.1))
save(fig, "03 Quality levels by place")

# 4. Cost of each effect (fps gained when it is off, at Ultra)
EFF = [("Reflections", "Reflections off"), ("Bounce lighting", "Bounce lighting off"), ("RT lamps", "RT lamps off"),
       ("Glass reflections", "Glass reflections off"), ("Ray Reconstruction", "Ray Reconstruction off"),
       ("Sun shadows", "Sun shadows off"), ("Water reflections", "Water reflections off")]
gain = {n: sum(f(p, k) - ultra[p] for p in places) / len(places) for n, k in EFF}
order4 = sorted(gain, key=gain.get)
fig, ax = frame("What each effect costs", "Frame rate gained by switching one effect off at Ultra. " + SUB.split(". ")[0] + ". Average of 10 places.")
y = list(range(len(order4)))
bars = ax.barh(y, [gain[n] for n in order4], color=BLUE, height=0.6)
ax.set_yticks(y, order4, fontsize=14)
hbar_labels(ax, bars, "+%.1f fps", pad=0.2)
style_x(ax, 2)
ax.set_xlim(0, 14)
save(fig, "04 What each effect costs")

# 5. Where the graphics card time goes at Ultra (ms per frame, by effect)
COLS = [("Bounce lighting", "bounce ms", BLUE), ("Reflections", "reflections ms", ORANGE), ("RT lamps", "lamps ms", AQUA),
        ("Sun shadows", "sun ms", YELLOW), ("Glass reflections", "glass ms", MAGENTA)]
order5 = sorted(places, key=lambda p: f(p, "Ray tracing on", "RT ms") + f(p, "Ray tracing on (end)", "RT ms"))
fig, ax = frame("Where the ray tracing time goes", "Graphics card milliseconds per frame at Ultra. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order5)))
left = [0.0] * len(order5)
for name, col, c in COLS:
    v = [(f(p, "Ray tracing on", col) + f(p, "Ray tracing on (end)", col)) / 2 for p in order5]
    ax.barh(y, v, left=left, color=c, height=0.62, label=name, edgecolor=SURF, linewidth=2)
    left = [a + b for a, b in zip(left, v)]
ax.set_yticks(y, order5, fontsize=13)
style_x(ax, 4, "milliseconds per frame (the rest of the frame is the game itself)")
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=12.5)
save(fig, "05 Where the time goes")

# 6. Share of the normal frame rate kept
fig, ax = frame("How much of the normal frame rate you keep", "Ray tracing off = 100%. " + SUB)
share = {k: 100 * sum(lvl[p][k] / off[p] for p in places) / len(places) for k in LEVELS}
y = list(range(len(LEVELS)))[::-1]
bars = ax.barh(y, [share[k] for k in LEVELS], color=[SEQ[0], SEQ[1], SEQ[2], SEQ[3], ORANGE], height=0.62)
ax.set_yticks(y, LEVELS, fontsize=14)
hbar_labels(ax, bars, "%.0f%%", pad=1)
style_x(ax, 20, "% of the frame rate with ray tracing off")
ax.set_xlim(0, 100)
save(fig, "06 Share of frame rate kept")

# 7. RT lamps by place
order7 = sorted(places, key=lambda p: f(p, "RT lamps off") - ultra[p])
fig, ax = frame("RT lamps: cheap in some places, costly in others", "Frame rate with RT lamps on and off, at Ultra. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order7)))
h = 0.36
b1 = ax.barh([i + h / 2 for i in y], [f(p, "RT lamps off") for p in order7], height=h - 0.04, color=GREY, label="RT lamps off")
b2 = ax.barh([i - h / 2 for i in y], [ultra[p] for p in order7], height=h - 0.04, color=BLUE, label="RT lamps on")
ax.set_yticks(y, order7, fontsize=13)
hbar_labels(ax, b1, "%.0f", color=INK2)
hbar_labels(ax, b2, "%.0f")
style_x(ax, 10)
ax.set_xlim(0, 75)
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=13)
save(fig, "07 RT lamps by place")

# 8. Ray Reconstruction on/off by place
order8 = sorted(places, key=lambda p: f(p, "Ray Reconstruction off") - ultra[p])
fig, ax = frame("Ray Reconstruction costs a few frames", "Frame rate with Ray Reconstruction on and off, at Ultra. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order8)))
b1 = ax.barh([i + h / 2 for i in y], [f(p, "Ray Reconstruction off") for p in order8], height=h - 0.04, color=GREY, label="Ray Reconstruction off")
b2 = ax.barh([i - h / 2 for i in y], [ultra[p] for p in order8], height=h - 0.04, color=BLUE, label="Ray Reconstruction on")
ax.set_yticks(y, order8, fontsize=13)
hbar_labels(ax, b1, "%.0f", color=INK2)
hbar_labels(ax, b2, "%.0f")
style_x(ax, 10)
ax.set_xlim(0, 80)
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=13)
save(fig, "08 Ray Reconstruction by place")

# 9. Ultra vs Insane
order9 = sorted(places, key=lambda p: lvl[p]["Insane"])
fig, ax = frame("Insane is for screenshots", "Ultra vs Insane frame rate. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order9)))
b1 = ax.barh([i + h / 2 for i in y], [lvl[p]["Ultra"] for p in order9], height=h - 0.04, color=BLUE, label="Ultra")
b2 = ax.barh([i - h / 2 for i in y], [lvl[p]["Insane"] for p in order9], height=h - 0.04, color=ORANGE, label="Insane")
ax.set_yticks(y, order9, fontsize=13)
hbar_labels(ax, b1, "%.0f")
hbar_labels(ax, b2, "%.0f")
style_x(ax, 10)
ax.set_xlim(0, 70)
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=13)
save(fig, "09 Ultra vs Insane")

# 10. Frame time: milliseconds per frame
order10 = sorted(places, key=lambda p: 1000 / ultra[p])
fig, ax = frame("Frame time: what ray tracing adds", "Milliseconds per frame, lower is better. Ultra vs ray tracing off. " + SUB.split(". ")[0] + ".", h=8.6)
y = list(range(len(order10)))
b1 = ax.barh([i + h / 2 for i in y], [1000 / off[p] for p in order10], height=h - 0.04, color=GREY, label="Ray tracing off")
b2 = ax.barh([i - h / 2 for i in y], [1000 / ultra[p] for p in order10], height=h - 0.04, color=BLUE, label="Ultra")
ax.set_yticks(y, order10, fontsize=13)
hbar_labels(ax, b1, "%.1f", color=INK2, pad=0.3)
hbar_labels(ax, b2, "%.1f", pad=0.3)
style_x(ax, 5, "milliseconds per frame")
ax.set_xlim(0, 38)
ax.legend(loc="lower right", frameon=False, labelcolor=INK, fontsize=13)
save(fig, "10 Frame time")

print("averages: off %.1f" % oavg, {k: round(v, 1) for k, v in lavg.items()})
print("kept:", {k: round(v) for k, v in share.items()})
print("gain:", {k: round(v, 1) for k, v in gain.items()})
print("ultra min/max:", min(ultra.values()), max(ultra.values()))
