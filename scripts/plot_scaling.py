import csv
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

if len(sys.argv) != 3:
    sys.exit("usage: plot_scaling.py summary.csv output.png")

with open(sys.argv[1], newline="", encoding="utf-8-sig") as f:
    rows = list(csv.DictReader(f))

clients = sorted({int(r["clients"]) for r in rows})
threads = sorted({int(r["threads"]) for r in rows})
panels = [
    ("median_max", "median"),
    ("p99_max", "p99"),
    ("mean_max", "mean"),
]
colors = ["#4c78a8", "#e45756", "#72b7b2", "#f58518"]
width = 0.8 / len(threads)

fig, axes = plt.subplots(1, len(panels), figsize=(14, 4.8), sharex=True)
for ax, (key, title) in zip(axes, panels):
    for i, t in enumerate(threads):
        vals = []
        for c in clients:
            match = [r for r in rows if int(r["threads"]) == t and int(r["clients"]) == c]
            vals.append(float(match[0][key]))
        xs = [n + (i - (len(threads) - 1) / 2) * width for n in range(len(clients))]
        label = "1 server thread" if t == 1 else f"{t} server threads"
        bars = ax.bar(xs, vals, width, label=label, color=colors[i % len(colors)])
        for bar, v in zip(bars, vals):
            ax.text(bar.get_x() + bar.get_width() / 2, v * 1.05, f"{v:g}",
                    ha="center", va="bottom", fontsize=7)
    ax.set_yscale("log")
    ax.set_xticks(range(len(clients)))
    ax.set_xticklabels([str(c) for c in clients])
    ax.set_xlabel("clients running at the same time")
    ax.set_title(title + " (worst of all runs)")
    ax.grid(axis="y", alpha=0.3)
axes[0].set_ylabel("round-trip latency per client (\u00b5s, log scale)")
axes[0].legend()
fig.suptitle("Server threads vs client count (unpinned, 20,000 samples per client, 5 runs)")
fig.tight_layout()
fig.savefig(sys.argv[2], dpi=150)
print("wrote", sys.argv[2])
