# The Nexus chart: average frame rate by quality level over five places (Astral Lounge, Neon Core, Ryujin Lobby,
# The Lodge, Abbas Seaweed Farm), RTX 5080, DLSS Quality, Frame Generation off. One version, no comparison (owner).
#   py -3 tools/make_compare_chart.py      writes "Nexus Images/Performance/11 Average fps 0.87.png"
import csv, glob, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MultipleLocator

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOGS = os.path.expanduser("~/Documents/My Games/Starfield/SFSE/Logs/Starlight Logs")
STAMPS = ["2026-12-26 21.17.33", "2026-12-26 21.09.01", "2026-12-26 20.35.45", "2026-12-26 20.43.29", "2026-12-26 20.52.29"]
ROWS = ["Ray tracing off", "Low", "Medium", "High", "Ultra", "Insane"]


def one(stamp):
    d = glob.glob(os.path.join(LOGS, "Bench " + stamp + "*"))[0]
    text = list(csv.DictReader(open(os.path.join(d, "results.csv"), encoding="utf-8", errors="replace")))
    fps = {r.get("setting") or r.get("picture"): float(r["fps"]) for r in text}
    find = lambda *p: [v for k, v in fps.items() if k.lower().startswith(p)]
    on = find("everything on", "ray tracing on", "all on but")
    v = {"Ray tracing off": find("ray tracing off")[0], "Ultra": sum(on) / len(on)}
    for level in ("Low", "Medium", "High", "Insane"):
        v[level] = fps["quality " + level] if "quality " + level in fps else fps["Quality " + level]
    return v


avg = {k: sum(one(s)[k] for s in STAMPS) / len(STAMPS) for k in ROWS}

SURF, INK, INK2, GRID = "#191919", "#efefef", "#9c9c9c", "#2e2e2e"
COLS = ["#a9a9a9", "#1d3f66", "#2a65a3", "#338ced", "#8fc3f6", "#e76624"]
plt.rcParams.update({"font.family": "DejaVu Sans", "figure.facecolor": SURF, "axes.facecolor": SURF, "savefig.facecolor": SURF,
                     "text.color": INK, "axes.labelcolor": INK2, "xtick.color": INK2, "ytick.color": INK2,
                     "axes.edgecolor": GRID, "font.size": 13})
fig, ax = plt.subplots(figsize=(12.8, 7.2), dpi=150)
fig.subplots_adjust(left=0.2, right=0.96, top=0.82, bottom=0.09)
fig.text(0.04, 0.93, "Average frame rate by quality level (0.87)", fontsize=22, fontweight="bold")
fig.text(0.04, 0.875, "RTX 5080, 2560x1440, DLSS Quality, Frame Generation off. Average of 5 places.", fontsize=12.5, color=INK2)
for s in ("top", "right", "left"):
    ax.spines[s].set_visible(False)
ax.tick_params(length=0)
y = list(range(len(ROWS)))[::-1]
for pos, name, col in zip(y, ROWS, COLS):
    ax.barh(pos, avg[name], height=0.62, color=col)
    ax.text(avg[name] + 0.8, pos, "%.0f fps" % avg[name], va="center", fontsize=13, fontweight="bold")
ax.set_yticks(y, ROWS, fontsize=14)
ax.xaxis.set_major_locator(MultipleLocator(20))
ax.grid(axis="x", color=GRID, lw=1)
ax.set_axisbelow(True)
ax.set_xlim(0, 125)
out = os.path.join(R, "Nexus Images", "Performance", "11 Average fps 0.87.png")
fig.savefig(out)
print(out)
print({k: round(v, 1) for k, v in avg.items()})
