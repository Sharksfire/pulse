import csv
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

if len(sys.argv) != 3:
    sys.exit("usage: plot_priority.py summary.csv output.png")

with open(sys.argv[1], newline="", encoding="utf-8-sig") as f:
    rows = list(csv.DictReader(f))

metrics = [
    ("median_max", "median"),
    ("p99_max", "p99"),
    ("mean_max", "mean"),
    ("max_us", "max"),
]
colors = ["#4c78a8", "#72b7b2", "#f58518", "#e45756"]
width = 0.2

fig, ax = plt.subplots(figsize=(10, 5.5))
for i, (key, label) in enumerate(metrics):
    xs = [n + (i - 1.5) * width for n in range(len(rows))]
    vals = [float(r[key]) for r in rows]
    bars = ax.bar(xs, vals, width, label=label, color=colors[i])
    for bar, v in zip(bars, vals):
        ax.text(bar.get_x() + bar.get_width() / 2, v * 1.08, f"{v:g}",
                ha="center", va="bottom", fontsize=7)

ax.set_yscale("log")
ax.set_xticks(range(len(rows)))
ax.set_xticklabels([r["scenario"] for r in rows])
ax.set_ylabel("round-trip latency (\u00b5s, log scale)")
ax.set_title("Priority experiment: worst of 5 runs per metric (100,000 samples each)")
ax.legend(title="metric")
ax.grid(axis="y", alpha=0.3)
fig.tight_layout()
fig.savefig(sys.argv[2], dpi=150)
print("wrote", sys.argv[2])
