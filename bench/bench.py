#!/usr/bin/env python3
"""Đo mọi chiến lược và ghi số liệu thô ra CSV. Chỉ dùng thư viện chuẩn của Python.

Cách đo:
  - Mỗi vòng chạy mọi cấu hình đúng một lần theo thứ tự ngẫu nhiên. Nhờ vậy nếu máy nóng lên
    hoặc có chương trình khác xen vào thì mọi cấu hình cùng chịu, không riêng cấu hình nào.
  - Các cấu hình chạy lần lượt, không chạy đồng thời.
  - Bản tuần tự là mẫu số của mọi speedup nên được đo nhiều lần hơn, rải trong cả vòng.
  - "copies" chạy N bản tuần tự độc lập cùng lúc, mỗi bản tính một ảnh thu nhỏ có 1/N số pixel.
    Các bản này không trao đổi gì và không chờ nhau, nên tổng tốc độ của chúng cho biết phần
    cứng cho phép tăng tốc khoảng bao nhiêu. Phải thu nhỏ ảnh vì nếu mỗi bản tính cả ảnh thì
    chúng chạy lâu gấp N lần bản MPI, CPU nóng lên và giảm xung, phép so sẽ không công bằng.
"""
import argparse
import csv
import math
import random
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STRATEGIES = ["block", "cyclic", "master", "guided", "steal"]
RANK_LINE = re.compile(r"^ +(\d+) +(\d+) +(\d+) +([\d.]+) +([\d.]+) +([\d.]+) +([\d.]+)( +\(master\))?$", re.M)


def field(text, pattern):
    match = re.search(pattern, text)
    if not match:
        sys.exit("Không đọc được kết quả của chương trình:\n" + text)
    return match.group(1)


def render_time(text):
    return float(field(text, r"Kết xuất +: ([\d.]+) s"))


def scaled(image, n):
    """Tham số của ảnh cùng tỉ lệ khung hình nhưng có khoảng 1/n số pixel."""
    scene, _, w, _, h = image
    k = 1 / math.sqrt(n)
    return [scene, "-w", str(round(int(w) * k)), "-h", str(round(int(h) * k))]


def pixels(image):
    return int(image[2]) * int(image[4])


def start(command):
    return subprocess.Popen(command, cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def finish(process):
    text, _ = process.communicate(timeout=600)
    if process.returncode != 0:
        sys.exit(f"Lệnh thất bại: {' '.join(process.args)}\n{text}")
    return text


def main():
    ap = argparse.ArgumentParser(description="Đo hiệu năng các chiến lược chia việc")
    ap.add_argument("--rounds", type=int, default=6, help="số vòng đo")
    ap.add_argument("--procs", default="2,4,6,8,12", help="các số tiến trình của cảnh chính")
    ap.add_argument("--chunks", default="1,2,8,16,32,64", help="các kích thước khối của master")
    ap.add_argument("--out", default="results/bench.csv")
    args = ap.parse_args()
    procs = [int(p) for p in args.procs.split(",")]
    top = max(procs)

    flake = ["scenes/flake.scene", "-w", "640", "-h", "480"]
    glass = ["scenes/glass.scene", "-w", "400", "-h", "300"]
    # (cảnh, chiến lược, số tiến trình, kích thước khối; 0 là mặc định)
    configs = [("flake", "seq", 1, 0)] * 4 + [("glass", "seq", 1, 0)] * 2
    configs += [("flake", s, p, 0) for p in procs for s in STRATEGIES + ["copies"]]
    configs += [("glass", s, top, 0) for s in STRATEGIES + ["copies"]]
    configs += [("flake", "master", top, int(c)) for c in args.chunks.split(",")]

    checksums = {}
    rows, rank_rows = [], []
    began = time.time()
    for round_no in range(1, args.rounds + 1):
        random.Random(round_no).shuffle(configs)
        for scene, strategy, p, chunk in configs:
            image = flake if scene == "flake" else glass
            work = balance = ""
            if strategy == "seq":
                texts = [finish(start(["bin/render_seq", *image]))]
                seconds = render_time(texts[0])
            elif strategy == "copies":
                small = scaled(image, p)
                outputs = [finish(q) for q in [start(["bin/render_seq", *small]) for _ in range(p)]]
                # Tổng tốc độ (pixel/giây) của N bản, đổi về thời gian để tính một ảnh đầy đủ.
                rate = sum(pixels(small) / render_time(t) for t in outputs)
                seconds = pixels(image) / rate
                texts = []  # ảnh thu nhỏ nên không so mã kiểm tra
            else:
                command = ["mpirun", "--use-hwthread-cpus", "-np", str(p), "bin/render_mpi", *image,
                           "--strategy", strategy] + (["--chunk", str(chunk)] if chunk else [])
                texts = [finish(start(command))]
                seconds = render_time(texts[0])
                work = field(texts[0], r"Mất cân bằng +: ([\d.]+)")
                balance = field(texts[0], r"việc, ([\d.]+) theo thời gian")
                for m in RANK_LINE.finditer(texts[0]):
                    rank_rows.append([round_no, scene, strategy, p, chunk, *m.groups()[:7]])
            for t in texts:  # tốc độ chỉ có nghĩa khi ảnh đúng
                checksum = field(t, r"Mã kiểm tra ảnh : (\w+)")
                if checksums.setdefault(scene, checksum) != checksum:
                    sys.exit(f"ẢNH SAI: {scene} {strategy} np={p} chunk={chunk}")
            rows.append([round_no, scene, strategy, p, chunk, f"{seconds:.4f}", work, balance])
        print(f"xong vòng {round_no}/{args.rounds} ({time.time() - began:.0f} s)", flush=True)

    out = ROOT / args.out
    out.parent.mkdir(exist_ok=True)
    with open(out, "w", newline="", encoding="utf-8") as f:
        csv.writer(f, lineterminator="\n").writerows(
            [["round", "scene", "strategy", "procs", "chunk", "seconds", "imb_work", "imb_time"], *rows])
    with open(out.with_name(out.stem + "_ranks.csv"), "w", newline="", encoding="utf-8") as f:
        csv.writer(f, lineterminator="\n").writerows(
            [["round", "scene", "strategy", "procs", "chunk", "rank", "tasks", "rows", "work_pct",
              "compute", "idle", "comm"], *rank_rows])
    print(f"Đã ghi {out}")


if __name__ == "__main__":
    main()
