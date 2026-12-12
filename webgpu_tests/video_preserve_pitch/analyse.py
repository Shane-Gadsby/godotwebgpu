#!/usr/bin/env python3
"""Dominant frequency of a recorded .wav over its settled part (default: after 1 s), as a table or a check.

analyse.py <file.wav> [--from SECONDS] [--to SECONDS]   prints "hz=<float> rms=<float>"
"""

import argparse
import sys
import wave

import numpy as np


def load(path):
    with wave.open(path, "rb") as w:
        channels, width, rate, frames = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(frames)
    if width == 2:
        data = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    elif width == 4:
        data = np.frombuffer(raw, dtype="<i4").astype(np.float64) / 2147483648.0
    else:
        sys.exit(f"unsupported sample width {width}")
    return data.reshape(-1, channels)[:, 0], rate


def dominant_hz(samples, rate):
    window = np.hanning(len(samples))
    spectrum = np.abs(np.fft.rfft(samples * window, n=len(samples) * 4))
    index = int(np.argmax(spectrum))
    # parabolic interpolation around the peak
    if 0 < index < len(spectrum) - 1:
        a, b, c = (
            np.log(spectrum[index - 1] + 1e-12),
            np.log(spectrum[index] + 1e-12),
            np.log(spectrum[index + 1] + 1e-12),
        )
        index += 0.5 * (a - c) / (a - 2 * b + c)
    return index * rate / (len(samples) * 4)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wav")
    ap.add_argument("--from", dest="start", type=float, default=1.0)
    ap.add_argument("--to", dest="end", type=float, default=None)
    args = ap.parse_args()
    samples, rate = load(args.wav)
    end = int(args.end * rate) if args.end else len(samples)
    part = samples[int(args.start * rate) : end]
    print(
        f"hz={dominant_hz(part, rate):.2f} rms={float(np.sqrt(np.mean(part**2))):.4f} seconds={len(samples) / rate:.2f}"
    )


if __name__ == "__main__":
    main()
