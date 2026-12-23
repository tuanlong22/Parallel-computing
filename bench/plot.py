#!/usr/bin/env python3
"""Vẽ biểu đồ và in bảng tổng hợp từ results/bench.csv và results/bench_ranks.csv."""
import csv
import sys
from collections import defaultdict
from pathlib import Path
from statistics import median

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

sys.stdout.reconfigure(encoding="utf-8")
RESULTS = Path(__file__).resolve().parent.parent / "results"
STRATEGIES = ["block", "cyclic", "master", "guided", "steal"]
# Màu gắn cố định với từng chiến lược ở mọi biểu đồ.
COLORS = dict(zip(STRATEGIES, ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac"]))
INK, MUTED, GRID = "#191919", "#666666", "#e4e4e4"

plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 10, "text.color": INK, "axes.labelcolor": MUTED,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.edgecolor": GRID, "axes.grid": True,
    "grid.color": GRID, "grid.linewidth": 0.8, "axes.axisbelow": True, "axes.spines.top": False,
    "axes.spines.right": False, "axes.spines.left": False, "xtick.major.size": 0, "ytick.major.size": 0,
    "xtick.minor.size": 0, "axes.titlesize": 12, "axes.titleweight": "bold", "axes.titlelocation": "left",
    "legend.frameon": False, "savefig.dpi": 170, "savefig.bbox": "tight",
})


def read(name):
    with open(RESULTS / name, encoding="utf-8") as f:
        return list(csv.DictReader(f))


def comma(value, digits=2):
    return f"{value:.{digits}f}".replace(".", ",")


class Bench:
    """Trung vị qua các vòng đo. Khóa của mọi bảng là (cảnh, chiến lược, số tiến trình, khối)."""

    def __init__(self):
        seconds, work, balance = defaultdict(list), defaultdict(list), defaultdict(list)
        for r in read("bench.csv"):
            key = (r["scene"], r["strategy"], int(r["procs"]), int(r["chunk"]))
            seconds[key].append(float(r["seconds"]))
            if r["imb_work"]:
                work[key].append(float(r["imb_work"]))
                balance[key].append(float(r["imb_time"]))
        self.samples = seconds
        self.seconds = {k: median(v) for k, v in seconds.items()}
        self.imb_work = {k: median(v) for k, v in work.items()}
        self.imb_time = {k: median(v) for k, v in balance.items()}
        self.procs = sorted({k[2] for k in seconds if k[0] == "flake" and k[1] == "block"})
        self.top = max(self.procs)

    def speedup(self, scene, strategy, procs, chunk=0):
        return self.seconds[scene, "seq", 1, 0] / self.seconds[scene, strategy, procs, chunk]


def plot_speedup(b):
    fig, ax = plt.subplots(figsize=(7.6, 4.4))
    x = [1] + b.procs
    curves = {s: [1] + [b.speedup("flake", s, p) for p in b.procs] for s in STRATEGIES + ["copies"]}
    ax.plot(x, curves["copies"], color=MUTED, lw=1.5, ls=(0, (4, 3)), zorder=2)
    for s in STRATEGIES:
        ax.plot(x, curves[s], color=COLORS[s], lw=2, marker="o", ms=6, mec="white", mew=1.2, zorder=3)
    # Nhãn ở cuối đường; đẩy các nhãn quá gần nhau ra và nối lại bằng đường dẫn.
    ends = sorted((v[-1], s) for s, v in curves.items())
    gap = 0.062 * max(v[-1] for v in curves.values())
    y = None
    for value, s in ends:
        y = value if y is None else max(value, y + gap)
        name = "các bản độc lập" if s == "copies" else s
        ax.annotate(f"{name}  {comma(value)}", (x[-1], value), (x[-1] + 0.55, y), va="center", fontsize=9.5,
                    arrowprops=dict(arrowstyle="-", color=MUTED if s == "copies" else COLORS[s], lw=1,
                                    relpos=(0, 0.5), shrinkB=5),
                    annotation_clip=False)
    ax.set(xlabel="Số tiến trình", ylabel="Speedup so với bản tuần tự", xticks=x, ylim=(0, None),
           title="Speedup theo số tiến trình (cảnh flake)")
    ax.grid(axis="x", visible=False)
    fig.savefig(RESULTS / "fig_speedup.png")


def plot_imbalance(b):
    fig, ax = plt.subplots(figsize=(7.2, 3.3))
    height = 0.34
    for i, s in enumerate(STRATEGIES):
        key = ("flake", s, b.top, 0)
        for offset, value, alpha in ((-height / 2 - 0.02, b.imb_work[key], 0.45),
                                     (height / 2 + 0.02, b.imb_time[key], 1)):
            ax.barh(i + offset, value, height, color=COLORS[s], alpha=alpha)
            ax.text(value + 0.03, i + offset, comma(value), va="center", fontsize=9)
    ax.axvline(1, color=MUTED, lw=1.5, ls=(0, (4, 3)))
    ax.set(yticks=range(len(STRATEGIES)), yticklabels=STRATEGIES,
           xlabel="Tiến trình nặng nhất / trung bình (1 là cân bằng hoàn hảo)",
           title=f"Mất cân bằng tải với {b.top} tiến trình (cảnh flake)")
    ax.invert_yaxis()
    ax.grid(axis="y", visible=False)
    handles = [plt.Rectangle((0, 0), 1, 1, color=MUTED, alpha=a) for a in (0.45, 1)]
    ax.legend(handles, ["theo khối lượng việc", "theo thời gian tính"], loc="lower right")
    fig.savefig(RESULTS / "fig_imbalance.png")


def plot_chunks(b):
    default = 4  # khối mặc định của chiến lược master, được đo với chunk = 0 trong CSV
    points = {default: b.speedup("flake", "master", b.top)}
    points.update({k[3]: b.speedup(*k) for k in b.seconds if k[:3] == ("flake", "master", b.top) and k[3]})
    chunks = sorted(points)
    fig, ax = plt.subplots(figsize=(6.6, 3.4))
    ax.plot(chunks, [points[c] for c in chunks], color=COLORS["master"], lw=2, marker="o", ms=7, mec="white")
    for c in chunks:
        ax.annotate(comma(points[c]), (c, points[c]), (0, 9), textcoords="offset points", ha="center", fontsize=9)
    ax.set_xscale("log", base=2)
    ax.set_xticks(chunks, [str(c) for c in chunks])
    ax.set(xlabel="Kích thước khối (số hàng)", ylabel="Speedup", ylim=(0, max(points.values()) * 1.2),
           title=f"Ảnh hưởng của kích thước khối (master, {b.top} tiến trình)")
    ax.grid(axis="x", visible=False)
    fig.savefig(RESULTS / "fig_chunk.png")


def plot_ranks(b):
    """Một vòng đo tiêu biểu: vòng có thời gian gần trung vị nhất của từng chiến lược."""
    ranks = read("bench_ranks.csv")
    fig, axes = plt.subplots(1, len(STRATEGIES), figsize=(11, 3.4), sharex=True, sharey=True)
    for ax, s in zip(axes, STRATEGIES):
        key = ("flake", s, b.top, 0)
        times = b.samples[key]
        round_no = min(range(len(times)), key=lambda i: abs(times[i] - b.seconds[key])) + 1
        rows = [r for r in ranks if (r["scene"], r["strategy"], int(r["procs"]), int(r["chunk"])) == key
                and int(r["round"]) == round_no]
        for r in rows:
            compute, idle, comm = (float(r[c]) for c in ("compute", "idle", "comm"))
            ax.barh(int(r["rank"]), compute, 0.7, color="#257de0")
            ax.barh(int(r["rank"]), idle, 0.7, left=compute, color="#d5d5d5")
            ax.barh(int(r["rank"]), comm, 0.7, left=compute + idle, color="#f47230")
        ax.set_title(s, fontsize=11)
        ax.set_xlabel("giây")
        ax.grid(axis="y", visible=False)
    axes[0].set(ylabel="rank", yticks=range(b.top))
    axes[0].invert_yaxis()
    handles = [plt.Rectangle((0, 0), 1, 1, color=c) for c in ("#257de0", "#d5d5d5", "#f47230")]
    fig.legend(handles, ["tính", "chờ", "truyền"], loc="upper right", ncol=3, bbox_to_anchor=(0.99, 1.08))
    fig.suptitle(f"Mỗi tiến trình dùng thời gian vào việc gì (flake, {b.top} tiến trình)", x=0.065, y=1.04,
                 ha="left", fontsize=12, fontweight="bold")
    fig.savefig(RESULTS / "fig_ranks.png")


def print_tables(b):
    for scene in ("flake", "glass"):
        base = b.samples[scene, "seq", 1, 0]
        print(f"\n{scene}: tuần tự {comma(median(base))} s (từ {comma(min(base))} đến {comma(max(base))})")
        print("chiến lược   P  khối  T (s)   [min - max]     S     E   lệch việc  lệch thời gian")
        for key in sorted((k for k in b.seconds if k[0] == scene and k[1] != "seq"),
                          key=lambda k: ((STRATEGIES + ["copies"]).index(k[1]), k[3], k[2])):
            _, s, p, chunk = key
            v, up = b.samples[key], b.speedup(*key)
            print(f"{s:9} {p:4} {chunk or '-':>5} {b.seconds[key]:6.3f} [{min(v):.3f} - {max(v):.3f}] {up:5.2f} "
                  f"{100 * up / p:4.0f}% {b.imb_work.get(key, float('nan')):8.2f} {b.imb_time.get(key, float('nan')):8.2f}")


if __name__ == "__main__":
    bench = Bench()
    print_tables(bench)
    for draw in (plot_speedup, plot_imbalance, plot_chunks, plot_ranks):
        draw(bench)
    print("\nĐã vẽ results/fig_speedup.png, fig_imbalance.png, fig_chunk.png, fig_ranks.png")
