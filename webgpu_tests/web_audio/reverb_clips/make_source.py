#!/usr/bin/env python3
"""The sound the reverb listening clips play: a clap, a plucked phrase, a damped chord and a clap, with silence between them
so that the reverb's tail is heard on its own. Plain numpy, written to a file of mono 32 bit floats (no header).

    make_source.py <rate> <out.f32> [--report]

Why it is made like this: the first set of clips used raw white-noise Karplus-Strong plucks and white-noise claps, which are
harsh and buzzy by construction (a weak fundamental, partials up to 22 kHz, a DC offset), and judged as such whatever the
reverb did. This source is produced the way a game sound is (webgpu_notes/TASKS.md section 3):

* A pluck is a string plucked at a point (a triangle as the initial state, so the fundamental is the strongest partial and the
  partials fall as 1/n^2), run through a Karplus-Strong loop with a fractional delay (an all-pass tuned to the pitch) and a
  loss filter that makes the highs die first, then a short mute. A little low-passed noise and a 2 ms band-passed tick give
  it a start. Zero mean throughout, a DC blocker on the end.
* A clap is three band-passed (700 to 3500 Hz) noise bursts a few milliseconds apart, with a decaying room-less tail.
* The whole is peak-normalised to -3 dBFS.

Events (seconds): clap 0.3; plucks A3 1.2, C#4 2.0, E4 2.8 (each damped after 0.5 s); an A major chord strummed at 3.8 and
damped after 0.45 s; silence; a clap at 7.0. 7.4 s in all.
"""

import sys

import numpy as np

DURATION = 7.4
PEAK_DBFS = -3.0


def bandpass(x, rate, low, high):
    """Zero-phase band-pass by FFT with raised-cosine edges one third of an octave wide."""
    n = len(x)
    spectrum = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1.0 / rate)
    gain = np.ones_like(f)
    for edge, rising in ((low, True), (high, False)):
        lo = edge / 2 ** (1 / 6)
        hi = edge * 2 ** (1 / 6)
        t = np.clip((np.log2(np.maximum(f, 1e-3)) - np.log2(lo)) / (np.log2(hi) - np.log2(lo)), 0.0, 1.0)
        ramp = 0.5 - 0.5 * np.cos(np.pi * t)
        gain *= ramp if rising else 1.0 - ramp
    return np.fft.irfft(spectrum * gain, n)


def lowpass_one_pole(x, cutoff, rate):
    a = 1.0 - np.exp(-2.0 * np.pi * cutoff / rate)
    out = np.empty_like(x)
    y = 0.0
    for i, v in enumerate(x):
        y += a * (v - y)
        out[i] = y
    return out


def dc_block(x, rate, cutoff=30.0):
    """A one-pole high-pass: y[n] = x[n] - x[n-1] + r y[n-1]."""
    r = 1.0 - 2.0 * np.pi * cutoff / rate
    out = np.empty_like(x)
    px = 0.0
    py = 0.0
    for i, v in enumerate(x):
        py = v - px + r * py
        px = v
        out[i] = py
    return out


def pluck(rate, hz, seconds, rng, pick=0.17, loss=0.9985, damp=0.06):
    """A plucked string. seconds is how long it rings before the mute; the result is a little longer (the mute's fade)."""
    exact = rate / hz
    # Loop delay = N whole samples + 0.5 (the two-point average) + d (the all-pass), d in [0.5, 1.5) where a first-order
    # all-pass is accurate.
    n = int(np.floor(exact - 1.0))
    d = exact - 0.5 - n
    c = (1.0 - d) / (1.0 + d)
    # The string's initial shape: a triangle with its peak at the pick position, which has a spectrum of sin(n pi p) / n^2.
    peak = max(1, int(n * pick))
    line = np.concatenate([
        np.linspace(0.0, 1.0, peak, endpoint=False),
        np.linspace(1.0, 0.0, n - peak, endpoint=False),
    ])
    # Some bite: noise low-passed at about the seventh partial, a tenth of the amplitude.
    noise = lowpass_one_pole(rng.uniform(-1.0, 1.0, n), min(7.0 * hz, 4000.0), rate)
    noise -= noise.mean()
    line = line - line.mean() + 0.1 * noise / max(np.abs(noise).max(), 1e-9)
    total = int(rate * (seconds + damp))
    out = np.empty(total)
    buf = line.copy()
    idx = 0
    prev = 0.0
    ap_x = 0.0
    ap_y = 0.0
    for i in range(total):
        v = buf[idx]
        out[i] = v
        filtered = 0.5 * (v + prev)
        prev = v
        ap = c * filtered + ap_x - c * ap_y
        ap_x = filtered
        ap_y = ap
        buf[idx] = loss * ap
        idx += 1
        if idx == n:
            idx = 0
    # The attack: a 2 ms band-passed tick, a tiny share of the note.
    tick_len = int(rate * 0.002)
    tick = bandpass(rng.uniform(-1.0, 1.0, 4096), rate, 1500.0, 5000.0)[:tick_len] * np.hanning(2 * tick_len)[tick_len:]
    out[:tick_len] += 0.12 * tick
    # The mute: a cosine fade over damp seconds from the end of seconds.
    fade_from = int(rate * seconds)
    fade = 0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, total - fade_from))
    out[fade_from:] *= fade
    # Body: a soft low-pass at 6 kHz keeps the pick's brightness without hiss.
    out = lowpass_one_pole(out, 6000.0, rate)
    return dc_block(out, rate)


def clap(rate, rng):
    """Three noise bursts 0, 9 and 19 ms apart, 700 to 3500 Hz, then a short decaying tail."""
    length = int(rate * 0.35)
    out = np.zeros(length)
    t = np.arange(length) / rate
    for offset, level, tau in ((0.0, 1.0, 0.006), (0.009, 0.8, 0.007), (0.019, 0.9, 0.05)):
        start = int(rate * offset)
        noise = bandpass(rng.uniform(-1.0, 1.0, length), rate, 700.0, 3500.0)
        env = np.zeros(length)
        env[start:] = np.exp(-t[: length - start] / tau)
        # A 0.4 ms attack so that it does not click.
        env[start : start + int(rate * 0.0004)] *= np.linspace(0.0, 1.0, int(rate * 0.0004))
        out += level * noise * env
    out -= out.mean()
    return dc_block(out, rate)


def make(rate):
    rng = np.random.default_rng(5)
    n = int(rate * DURATION)
    mono = np.zeros(n)

    def add(start, sound, level=1.0):
        i = int(rate * start)
        j = min(n, i + len(sound))
        mono[i:j] += level * sound[: j - i]

    add(0.3, clap(rate, rng), 1.0)
    add(1.2, pluck(rate, 220.0, 0.5, rng))
    add(2.0, pluck(rate, 277.18, 0.5, rng))
    add(2.8, pluck(rate, 329.63, 0.5, rng))
    for k, hz in enumerate((220.0, 329.63, 440.0, 554.37)):
        add(3.8 + 0.025 * k, pluck(rate, hz, 0.45, rng), 0.7)
    add(7.0, clap(rate, rng), 1.0)
    mono -= mono.mean()
    mono *= 10.0 ** (PEAK_DBFS / 20.0) / np.abs(mono).max()
    return mono


def report(x, rate):
    peak = np.abs(x).max()
    spec = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1.0 / rate)
    total = spec.sum()
    print(
        f"peak {20 * np.log10(peak):.2f} dBFS, mean {x.mean():.2e}, rms {20 * np.log10(np.sqrt((x**2).mean())):.1f} dBFS"
    )
    print(f"energy above 12 kHz: {10 * np.log10(spec[f > 12000].sum() / total):.1f} dB re total")
    print(f"energy above 6 kHz:  {10 * np.log10(spec[f > 6000].sum() / total):.1f} dB re total")
    for name, start, stop, hz in (
        ("A3 pluck", 1.2, 1.8, 220.0),
        ("C#4 pluck", 2.0, 2.6, 277.18),
        ("E4 pluck", 2.8, 3.4, 329.63),
    ):
        seg = x[int(rate * start) : int(rate * stop)]
        s = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 18)) ** 2
        ff = np.fft.rfftfreq(1 << 18, 1.0 / rate)
        top = ff[np.argmax(s)]
        partials = []
        for k in range(1, 9):
            band = (ff > hz * k * 0.97) & (ff < hz * k * 1.03)
            partials.append(10 * np.log10(s[band].max() / s.max()))
        cents = 1200 * np.log2(top / hz)
        print(
            f"{name}: strongest at {top:.1f} Hz ({cents:+.1f} cents vs {hz}), partial levels 1..8 (dB re strongest): "
            + " ".join(f"{p:.0f}" for p in partials)
        )


def main():
    rate = int(sys.argv[1])
    x = make(rate)
    with open(sys.argv[2], "wb") as f:
        f.write(x.astype("<f4").tobytes())
    if "--report" in sys.argv:
        report(x, rate)


if __name__ == "__main__":
    main()
