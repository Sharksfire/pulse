#!/usr/bin/env python3
"""Plot Pulse latency from the client's --csv output.

Usage:
    python plot_latency.py latency.csv                 # writes latency.png
    python plot_latency.py latency.csv -o docs/latency.png --title "same CPU"

The input is what `pulse --client PID CHANNEL --count N --csv` prints:
a header line "sequence,latency_ns" and one line per round trip. Lines
before the header (like an ssh banner) are ignored.

The plot has two panels: a histogram on a log time axis, and the cumulative
curve, which shows the share of round trips that finished within a given time.
The cumulative panel marks the median, p95, p99 and max, using the same
nearest-rank method as the C++ code.
"""
import argparse
import math
import sys

import matplotlib

matplotlib.use("Agg")  # draw to a file, no window needed
import matplotlib.pyplot as plt


def read_samples(path):
    """Return the latencies in microseconds."""
    samples = []
    seen_header = False
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if not seen_header:
                seen_header = line == "sequence,latency_ns"
                continue
            if not line:
                continue
            parts = line.split(",")
            if len(parts) != 2 or not parts[1].isdigit():
                raise ValueError(f"Bad line in {path}: {line!r}")
            samples.append(int(parts[1]) / 1000.0)
    if not seen_header:
        raise ValueError(f"No 'sequence,latency_ns' header found in {path}")
    if not samples:
        raise ValueError(f"No samples in {path}")
    return samples


def percentile(sorted_values, permille):
    """Nearest rank: the value at rank ceil(p * N), same as pulse::summarize."""
    rank = (permille * len(sorted_values) + 999) // 1000
    return sorted_values[rank - 1]


def log_bins(lo, hi, per_decade=20):
    """Bin edges spaced evenly on a log scale, covering lo to hi."""
    first = math.floor(math.log10(lo) * per_decade)
    last = math.ceil(math.log10(hi) * per_decade)
    if last == first:
        last += 1
    return [10 ** (i / per_decade) for i in range(first, last + 1)]


def main():
    ap = argparse.ArgumentParser(description="Plot Pulse latency from --csv output")
    ap.add_argument("csv", help="file with the client's --csv output")
    ap.add_argument("-o", "--output", help="image to write (default: the csv name with .png)")
    ap.add_argument("--title", default="Pulse round-trip latency")
    args = ap.parse_args()

    try:
        values = read_samples(args.csv)
    except (OSError, ValueError) as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1

    s = sorted(values)
    n = len(s)
    marks = [("median", percentile(s, 500)), ("p95", percentile(s, 950)),
             ("p99", percentile(s, 990)), ("max", s[-1])]

    fig, (ax_h, ax_c) = plt.subplots(2, 1, figsize=(9, 8), sharex=True)

    ax_h.hist(values, bins=log_bins(s[0], s[-1]), color="#3b6ea5")
    ax_h.set_xscale("log")
    ax_h.set_yscale("log")  # the tail is a handful of samples next to thousands
    ax_h.set_ylabel("round trips (log scale)")
    ax_h.set_title(f"{args.title} ({n:,} samples)")
    ax_h.grid(True, which="both", alpha=0.25)

    ax_c.plot(s, [100.0 * (i + 1) / n for i in range(n)], color="#3b6ea5")
    for label, value in marks:
        ax_c.axvline(value, color="#b5532b", linestyle="--", linewidth=1)
        ax_c.annotate(f"{label} {value:.3g} us", (value, 50), rotation=90,
                      xytext=(-4, 0), textcoords="offset points",
                      ha="right", va="center", fontsize=8, color="#b5532b")
    ax_c.set_xlabel("round trip (microseconds, log scale)")
    ax_c.set_ylabel("finished within this time (%)")
    ax_c.set_ylim(0, 100.5)
    ax_c.grid(True, which="both", alpha=0.25)

    fig.tight_layout()
    out = args.output or (args.csv.rsplit(".", 1)[0] + ".png")
    fig.savefig(out, dpi=150)
    print(f"Wrote {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())