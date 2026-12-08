#!/usr/bin/env python3
"""Analysis for webgpu_tests/fsr3_frame_generation/run.sh.

  analyse.py pacing <GODOT_DLSS_FG_LOG file> [--skip N]
      Presented-frame interval spread from the presenter's log (`fg frame_start thread_done real_present_end
      real_present_begin gen_done gen_present_begin`, microseconds, only with GODOT_DLSS_FG_LOG): the generated frame is
      on its way to the display when the GPU is done with its copy (gen_done, seen by a thread that does nothing else) and
      its present has been called, whichever is later; the real frame when its present call starts. The two
      merged in time order, their intervals, and how evenly the real frame sits between two generated ones. On a FIFO
      swap chain the compositor decides what the viewer sees; with immediate, mailbox or a variable refresh display these
      are the times the frames appear. Prints one `PACING key=value ...` line.
  analyse.py psnr <dir with real_N/gen_N PNGs> <truth dir with real_M PNGs> --first A --last B
      Frame generation's 60 Hz run against a 120 Hz run of the same camera path: generated frame N is the truth frame 2N
      (time (N + 1/2 + 1) / 60 against frame M at (M + 1) / 120) and real frame N is 2N + 1. Prints one
      `PSNR key=value ...` line (mean dB over the range, alpha ignored).
"""
import argparse
import math
import os
import statistics
import sys


def pacing(path, skip):
    rows = []
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) >= 7 and p[0] == "fg":
                rows.append([int(x) for x in p[1:7]])
    rows = rows[skip:]
    if len(rows) < 20:
        print("PACING error=too_few_frames n=%d" % len(rows))
        return 1
    events = []
    rows = [[start, thread_done, real_end, real, max(done, gen_present)] for start, thread_done, real_end, real, done, gen_present in rows]
    for start, thread_done, real_end, real, done in rows:
        events.append((done, "g"))
        events.append((real, "r"))
    events.sort()
    times = [t for t, _ in events]
    intervals = [(b - a) / 1000.0 for a, b in zip(times, times[1:])]
    real_times = sorted(r[3] for r in rows)
    real_intervals = [(b - a) / 1000.0 for a, b in zip(real_times, real_times[1:])]
    # Where the real frame sits between its generated frame and the next one: 0.5 is even pacing.
    gens = sorted(r[4] for r in rows)
    balance = []
    for start, thread_done, real_end, real, done in rows:
        later = [g for g in gens if g > done]
        if later and later[0] - done > 0:
            balance.append((real - done) / (later[0] - done))
    srt = sorted(intervals)
    mean = statistics.mean(intervals)
    latency = statistics.mean((r[3] - r[0]) / 1000.0 for r in rows)
    print(
        "PACING n=%d presented_interval_mean_ms=%.3f presented_interval_std_ms=%.3f presented_interval_p99_ms=%.3f"
        " presented_interval_max_ms=%.3f cv=%.3f real_interval_std_ms=%.3f balance_mean=%.3f balance_std=%.3f latency_ms=%.2f"
        % (len(rows), mean, statistics.pstdev(intervals), srt[int(len(srt) * 0.99)], srt[-1], statistics.pstdev(intervals) / mean,
           statistics.pstdev(real_intervals), statistics.mean(balance), statistics.pstdev(balance), latency)
    )
    return 0


def load(path):
    import numpy as np
    from PIL import Image
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def psnr(a, b):
    mse = ((a - b) ** 2).mean()
    return 99.0 if mse == 0 else 10 * math.log10(255.0 * 255.0 / mse)


def psnr_run(run_dir, truth_dir, first, last):
    gen_db, real_db = [], []
    for n in range(first, last):
        gen_db.append(psnr(load(os.path.join(run_dir, "gen_%05d.png" % n)), load(os.path.join(truth_dir, "real_%05d.png" % (2 * n)))))
        real_db.append(psnr(load(os.path.join(run_dir, "real_%05d.png" % n)), load(os.path.join(truth_dir, "real_%05d.png" % (2 * n + 1)))))
    print("PSNR frames=%d generated_db=%.2f real_db=%.2f generated_min_db=%.2f" % (len(gen_db), statistics.mean(gen_db), statistics.mean(real_db), min(gen_db)))
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pacing")
    p.add_argument("log")
    p.add_argument("--skip", type=int, default=120)
    q = sub.add_parser("psnr")
    q.add_argument("run_dir")
    q.add_argument("truth_dir")
    q.add_argument("--first", type=int, required=True)
    q.add_argument("--last", type=int, required=True)
    args = ap.parse_args()
    if args.cmd == "pacing":
        return pacing(args.log, args.skip)
    return psnr_run(args.run_dir, args.truth_dir, args.first, args.last)


if __name__ == "__main__":
    sys.exit(main())
