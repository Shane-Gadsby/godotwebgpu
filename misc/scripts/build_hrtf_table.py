#!/usr/bin/env python3
"""Builds the compact HRTF table (thirdparty/sadie_ii/sadie_d1_hrtf.h) from a SADIE II HRIR SOFA file.

    python3 misc/scripts/build_hrtf_table.py D1_48K_24bit_256tap_FIR_SOFA.sofa [-o thirdparty/sadie_ii/sadie_d1_hrtf.h]

Needs numpy and h5py (a SOFA file is an HDF5 file). The input is SADIE II V2-2, subject D1 (Neumann KU100 dummy head),
`D1/48K_24bit/D1_48K_24bit_256tap_FIR_SOFA.sofa` in https://zenodo.org/records/12092466 (D1_HRIR_SOFA.zip).
Pass --expect-sha256 to refuse any other file. The script is deterministic: the same SOFA gives the same bytes.

Every change made to the measured data, in order (the output header repeats this list):

 1. Every measured HRIR (256 taps, 48 kHz, both ears) is turned into a minimum-phase filter with the same magnitude
    response (homomorphic method, 1024-point cepstrum) and a pure delay. The delay is the slope of the excess phase
    (measured phase minus minimum phase) between 100 Hz and 1.5 kHz. The two ears' delays are then reduced to
    their difference, so the ear nearer the source has delay 0 and the other has the interaural time difference.
 2. The measurements are resampled onto a regular grid of rings: one ring every 10 degrees of elevation from -90 to 90,
    each ring with as many equally spaced azimuths as give about 10 degrees of arc (1 at the poles). The measurements
    themselves lie on rings of constant elevation, so a grid point blends linearly (filters and delays) between the two
    nearest measured rings, and in each of them between the two nearest azimuths; a grid point on a measured point
    takes it unchanged.
 3. The filters are cut to 128 taps, with a half-Hann fade over the last 16.
 4. The level is scaled so the mean energy of a filter over the grid is 0.5 (a constant-power pan has 0.5 per ear on
    average), keeping the interaural level differences.
 5. Each filter is stored as 16-bit integers with its own scale factor; delays in 1/64 sample.

The runtime (servers/audio/audio_hrtf.cpp) interpolates between grid points, resamples to the mix rate and cuts the
filter shorter for lower quality settings.
"""

import argparse
import hashlib
import math
import sys

import numpy as np

try:
    import h5py
except ImportError:
    sys.exit("h5py is needed to read SOFA files: pip install h5py numpy")

FFT_SIZE = 1024
GRID_STEP_DEG = 10.0
OUT_TAPS = 128
FADE_TAPS = 16
DELAY_UNIT = 64  # Stored delays are in 1/64 sample.
PHASE_FIT_HZ = (100.0, 1500.0)
QUALITY_TAPS = (48, 96, 128)

NOTICE = (
    "SADIE Database Copyright 2018 The University of York\n"
    "This product includes data developed at The Audio Lab, University of York, UK (Cal Armstrong, Lewis Thresh,\n"
    "Gavin Kearney) as part of the SADIE Project.\n"
    "\n"
    'Licensed under the Apache License, Version 2.0 (the "License"); you may not use this database except in\n'
    "compliance with the License. You may obtain a copy of the License at http://www.apache.org/licenses/LICENSE-2.0\n"
    "\n"
    "THIS DATA WAS MODIFIED from the original SADIE II V2-2 subject D1 (Neumann KU100) HRIR measurements: it was\n"
    "converted to minimum-phase filters with separate interaural delays, regridded, shortened, rescaled and\n"
    "quantised, by misc/scripts/build_hrtf_table.py (the steps are listed there). The original data is at\n"
    "https://zenodo.org/records/12092466 (DOI 10.5281/zenodo.12092466)."
)


def read_sofa(path):
    with h5py.File(path, "r") as f:
        ir = np.array(f["Data.IR"], dtype=np.float64)  # M x 2 x N
        pos = np.array(f["SourcePosition"], dtype=np.float64)
        rate = float(np.array(f["Data.SamplingRate"]).reshape(-1)[0])
        ptype = f["SourcePosition"].attrs.get("Type", b"spherical")
        if isinstance(ptype, bytes):
            ptype = ptype.decode()
        ptype = str(ptype).lower()
    if ptype.startswith("cart"):
        x, y, z = pos[:, 0], pos[:, 1], pos[:, 2]
        az = np.degrees(np.arctan2(y, x))
        el = np.degrees(np.arctan2(z, np.hypot(x, y)))
    else:
        az, el = pos[:, 0], pos[:, 1]
    return ir, az, el, rate


def unit_vectors(az_deg, el_deg):
    # SOFA: x front, y left, z up; azimuth counter-clockwise from the front.
    az = np.radians(az_deg)
    el = np.radians(el_deg)
    return np.stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)], axis=-1)


def min_phase_and_delay(h, rate):
    """h: (..., N) real. Returns (min-phase filters (..., N), delay in samples (...))."""
    n = FFT_SIZE
    spec = np.fft.rfft(h, n, axis=-1)
    mag = np.maximum(np.abs(spec), 1e-9)
    cep = np.fft.irfft(np.log(mag), n, axis=-1)
    fold = np.zeros_like(cep)
    fold[..., 0] = cep[..., 0]
    fold[..., 1 : n // 2] = 2.0 * cep[..., 1 : n // 2]
    fold[..., n // 2] = cep[..., n // 2]
    hmin_spec = np.exp(np.fft.rfft(fold, n, axis=-1))
    hmin = np.fft.irfft(hmin_spec, n, axis=-1)[..., : h.shape[-1]]
    # Excess phase: measured minus minimum, fitted with a line through the low band.
    freqs = np.arange(n // 2 + 1) * rate / n
    band = (freqs >= PHASE_FIT_HZ[0]) & (freqs <= PHASE_FIT_HZ[1])
    ratio = spec[..., band] / hmin_spec[..., band]
    phase = np.unwrap(np.angle(ratio), axis=-1)
    w = 2.0 * np.pi * freqs[band]
    wc = w - w.mean()
    slope = (wc * (phase - phase.mean(axis=-1, keepdims=True))).sum(axis=-1) / (wc * wc).sum()
    delay_sec = -slope
    return hmin, delay_sec * rate


def grid_layout():
    rings = []
    el = -90.0
    while el <= 90.0 + 1e-9:
        count = (
            1 if abs(abs(el) - 90.0) < 1e-9 else max(1, int(round(360.0 * math.cos(math.radians(el)) / GRID_STEP_DEG)))
        )
        rings.append((el, count))
        el += GRID_STEP_DEG
    return rings


def lsd_db(full, cut, rate):
    """Mean log-spectral distance in dB between two sets of filters over 100 Hz to 16 kHz."""
    a = np.abs(np.fft.rfft(full, 512, axis=-1))
    b = np.abs(np.fft.rfft(cut, 512, axis=-1))
    f = np.arange(257) * rate / 512
    band = (f >= 100) & (f <= 16000)
    d = 20.0 * np.log10(np.maximum(a[..., band], 1e-9) / np.maximum(b[..., band], 1e-9))
    return float(np.sqrt((d * d).mean()))


def fade_window(taps, fade):
    w = np.ones(taps)
    k = np.arange(fade)
    w[taps - fade :] = 0.5 * (1.0 + np.cos(np.pi * (k + 1) / (fade + 1)))
    return w


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sofa")
    ap.add_argument("-o", "--output", default="thirdparty/sadie_ii/sadie_d1_hrtf.h")
    ap.add_argument("--expect-sha256", help="refuse an input whose SHA-256 differs")
    ap.add_argument("--source-name", default="SADIE II V2-2, subject D1 (Neumann KU100), 48 kHz, 256 taps")
    args = ap.parse_args()

    digest = hashlib.sha256(open(args.sofa, "rb").read()).hexdigest()
    if args.expect_sha256 and digest != args.expect_sha256.lower():
        sys.exit(f"SHA-256 mismatch: {digest}")

    ir, az, el, rate = read_sofa(args.sofa)
    m = ir.shape[0]
    print(f"measurements {m}, taps {ir.shape[2]}, rate {rate:.0f} Hz, sha256 {digest}")
    if abs(rate - 48000.0) > 0.5:
        sys.exit("expected a 48 kHz file")

    hmin, delay = min_phase_and_delay(ir, rate)  # (M,2,N), (M,2)
    itd = delay[:, 0] - delay[:, 1]  # left minus right, samples
    delay = delay - delay.min(axis=1, keepdims=True)
    print(
        f"interaural delay: max {np.abs(itd).max() / rate * 1000.0:.3f} ms, at 90 deg left {float(np.abs(itd[np.argmin(np.abs(az - 90.0) + np.abs(el))]) / rate * 1000.0):.3f} ms"
    )
    print(
        f"largest delay {delay.max():.1f} samples, which fits the 1/64 sample unit: {delay.max() * DELAY_UNIT < 65535}"
    )

    src = unit_vectors(az, el)
    rings = grid_layout()
    grid_dirs = []
    for ring_el, count in rings:
        for k in range(count):
            grid_dirs.append((360.0 * k / count, ring_el))
    g = len(grid_dirs)
    gv = unit_vectors(np.array([d[0] for d in grid_dirs]), np.array([d[1] for d in grid_dirs]))

    # The measured points lie on rings of equal elevation: interpolate across those rings the way the runtime does
    # across the grid's.
    src_el_values = np.unique(np.round(el, 3))
    src_rings = []
    for e in src_el_values:
        idx = np.where(np.abs(el - e) < 1e-3)[0]
        idx = idx[np.argsort(az[idx] % 360.0)]
        src_rings.append((float(e), idx, az[idx] % 360.0))

    def ring_point(ring, azimuth):
        """Filters and delays of one measured ring at an azimuth: linear between its two nearest azimuths."""
        _, idx, azs = ring
        if len(idx) == 1:
            return hmin[idx[0]], delay[idx[0]], 0.0
        k1 = np.searchsorted(azs, azimuth % 360.0) % len(idx)
        k0 = (k1 - 1) % len(idx)
        a0, a1 = azs[k0], azs[k1]
        span = (a1 - a0) % 360.0
        frac = ((azimuth - a0) % 360.0) / span if span > 0 else 0.0
        gap = span
        return (
            (1.0 - frac) * hmin[idx[k0]] + frac * hmin[idx[k1]],
            (1.0 - frac) * delay[idx[k0]] + frac * delay[idx[k1]],
            gap,
        )

    filt = np.zeros((g, 2, ir.shape[2]))
    dly = np.zeros((g, 2))
    err = np.zeros(g)
    for i, (grid_az, grid_el) in enumerate(grid_dirs):
        j1 = int(np.searchsorted(src_el_values, grid_el))
        j1 = min(max(j1, 1), len(src_rings) - 1)
        j0 = j1 - 1
        e0, e1 = src_rings[j0][0], src_rings[j1][0]
        wgt1 = min(max((grid_el - e0) / (e1 - e0), 0.0), 1.0)
        f0, d0, _ = ring_point(src_rings[j0], grid_az)
        f1, d1, _ = ring_point(src_rings[j1], grid_az)
        filt[i] = (1.0 - wgt1) * f0 + wgt1 * f1
        dly[i] = (1.0 - wgt1) * d0 + wgt1 * d1
        dots = src @ gv[i]
        err[i] = np.degrees(np.arccos(np.clip(dots.max(), -1, 1)))
    gap = float(np.diff(src_el_values).max())
    print(
        f"grid points {g}, nearest measured point: mean {err.mean():.2f} deg, max {err.max():.2f} deg "
        f"(elevation gap between measured rings up to {gap:.1f} deg)"
    )

    full = filt.copy()
    filt = filt[..., :OUT_TAPS] * fade_window(OUT_TAPS, FADE_TAPS)
    energy = (filt**2).sum(axis=-1).mean()
    gain = math.sqrt(0.5 / energy)
    filt *= gain
    full *= gain
    print(f"level scale {gain:.4f}")
    for q in QUALITY_TAPS:
        cut = full[..., :q] * fade_window(q, max(4, q // 8))
        distance = lsd_db(full, cut, rate)
        print(f"  {q:3d} taps: mean log-spectral distance to the full 256-tap minimum-phase filters {distance:.2f} dB")
    beyond = (full[..., OUT_TAPS:] ** 2).sum() / max((full**2).sum(), 1e-12)
    print(f"energy beyond tap 128 (of the minimum-phase filters): {beyond:.5f} of total")

    scale = np.abs(filt).max(axis=-1) / 32767.0
    scale = np.maximum(scale, 1e-12).astype(np.float32)
    q16 = np.round(filt / scale[..., None]).astype(np.int16)
    dly_q = np.round(dly * DELAY_UNIT).astype(np.uint16)

    lines = []
    lines.append("// Generated by misc/scripts/build_hrtf_table.py. Do not edit.")
    lines.append(f"// Source: {args.source_name}")
    lines.append(f"// Input SHA-256: {digest}")
    lines.append("//")
    for ln in NOTICE.split("\n"):
        lines.append(("// " + ln).rstrip())
    lines.append("")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <cstdint>")
    lines.append("")
    lines.append("namespace SadieD1Hrtf {")
    lines.append("constexpr int RATE = 48000;")
    lines.append(f"constexpr int TAPS = {OUT_TAPS};")
    lines.append(f"constexpr int RING_COUNT = {len(rings)};")
    lines.append(f"constexpr int DIRECTION_COUNT = {g};")
    lines.append(f"constexpr float RING_STEP_DEG = {GRID_STEP_DEG:.1f}f;")
    lines.append(f"constexpr float DELAY_UNIT = 1.0f / {DELAY_UNIT}.0f;")
    lines.append(
        "// Elevation of each ring in degrees from -90 and the number of azimuths in it (0, 360 / n, ...; counter-clockwise from the front, left positive)."
    )
    lines.append("constexpr uint16_t RING_AZIMUTHS[RING_COUNT] = {{ {} }};".format(", ".join(str(c) for _, c in rings)))
    lines.append(
        "// Per direction (ring by ring, azimuth by azimuth): left then right delay in DELAY_UNIT samples, the contralateral ear carries the interaural delay."
    )
    lines.append("constexpr uint16_t DELAYS[DIRECTION_COUNT * 2] = {")
    flat = dly_q.reshape(-1)
    for i in range(0, len(flat), 16):
        lines.append("\t" + ", ".join(str(int(v)) for v in flat[i : i + 16]) + ",")
    lines.append("};")
    lines.append("// Per direction and ear: the factor that turns the 16-bit taps into the filter.")
    lines.append("constexpr float SCALES[DIRECTION_COUNT * 2] = {")
    sf = scale.reshape(-1)
    for i in range(0, len(sf), 6):
        lines.append("\t" + ", ".join(f"{float(v):.9g}f" for v in sf[i : i + 6]) + ",")
    lines.append("};")
    lines.append("// Per direction and ear: TAPS minimum-phase filter taps.")
    lines.append("constexpr int16_t FILTERS[DIRECTION_COUNT * 2 * TAPS] = {")
    qf = q16.reshape(-1)
    for i in range(0, len(qf), 24):
        lines.append("\t" + ",".join(str(int(v)) for v in qf[i : i + 24]) + ",")
    lines.append("};")
    lines.append("} // namespace SadieD1Hrtf")
    lines.append("")
    with open(args.output, "w", newline="\n") as out:
        out.write("\n".join(lines))
    print(f"wrote {args.output} ({sum(len(x) + 1 for x in lines)} bytes)")


if __name__ == "__main__":
    main()
