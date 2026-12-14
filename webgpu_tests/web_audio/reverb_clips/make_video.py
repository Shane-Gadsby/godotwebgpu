#!/usr/bin/env python3
"""Turns a few clips of one scene into one captioned video for the board: a scrolling spectrogram of the sound, a caption
saying which clip is playing, a clock (seconds into the clip, as the performance counts them), optional notes saying what to
listen for and when, and the sound itself.

    make_video.py --out <out.mp4> --title "Hall next door, native" \\
        --segment "REVERB OFF=off.wav" --segment "ONE REVERB FOR EVERY SOUND=one.wav" --segment "THE HALL'S OWN REVERB=per.wav" \\
        [--crop-from 3.5] [--note "4.3,7,The chord stops here: listen to what is left"]...

Each segment is "caption=file.wav". --crop-from starts every segment that many seconds in (a short A/B of the interesting part),
and a --note's times are seconds of the uncropped performance. Needs ffmpeg, ffprobe and numpy.

The sound is encoded the way it was recorded and is not touched except for ONE gain for the whole video, so the clips keep their
loudness relative to each other: the segments are joined (48 kHz, 32 bit float, no resampling when they already are 48 kHz),
the joined sound's integrated loudness and true peak are measured (EBU R128), and the gain takes it to -16 LUFS unless that
would put the true peak above -1.5 dBTP, in which case the peak wins. AAC at 192 kbps, 48 kHz. Not loudnorm: its dynamic mode
rides the gain up and down during the clip, and flattens exactly the tails that are being compared. After encoding, the mp4 is
decoded and its spectrum compared with the gain-applied source, in third-octave bands from 100 Hz to 15 kHz: the difference must
stay under 1 dB or the script exits 1.
"""

import argparse
import re
import subprocess
import sys
import tempfile
import wave

import numpy as np

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
GAP = 0.8  # Seconds of silence between segments.
RATE = 48000
TARGET_LUFS = -16.0
MAX_TRUE_PEAK = -1.5  # dBTP; the board's rule is under -1.
BAND_TOLERANCE_DB = 1.0
HEAD = 150  # Height of the caption band above the spectrogram.


def run(args, **kw):
    return subprocess.run(args, check=True, **kw)


def wav_info(path):
    with wave.open(path) as w:
        return w.getnframes() / w.getframerate(), w.getframerate()


def measure(path):
    """Integrated loudness (LUFS) and true peak (dBTP) of a file, from ffmpeg's ebur128."""
    out = subprocess.run(
        ["ffmpeg", "-hide_banner", "-nostats", "-i", path, "-af", "ebur128=peak=true", "-f", "null", "-"],
        capture_output=True,
        text=True,
        check=True,
    ).stderr
    summary = out[out.rindex("Summary:") :]
    loudness = float(re.search(r"I:\s+(-?[\d.]+) LUFS", summary).group(1))
    peak = float(re.search(r"Peak:\s+(-?[\d.]+) dBFS", summary).group(1))
    return loudness, peak


def decode(path, extra=()):
    raw = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-loglevel",
            "error",
            "-i",
            path,
            *extra,
            "-f",
            "f32le",
            "-ac",
            "2",
            "-ar",
            str(RATE),
            "-",
        ],
        capture_output=True,
        check=True,
    ).stdout
    return np.frombuffer(raw, dtype="<f4").reshape(-1, 2)


def third_octave_db(x):
    """Energy in third-octave bands from 100 Hz to 15 kHz (both channels summed), in dB."""
    spec = (np.abs(np.fft.rfft(x, axis=0)) ** 2).sum(axis=1)
    f = np.fft.rfftfreq(len(x), 1.0 / RATE)
    centres = 1000.0 * 2.0 ** (np.arange(-10, 14) / 3.0)
    bands = []
    for c in centres:
        if c < 100.0 or c * 2 ** (1 / 6) > 15000.0:
            continue
        sel = (f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))
        bands.append((c, 10 * np.log10(spec[sel].sum() + 1e-20)))
    return bands


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--title", required=True)
    ap.add_argument("--segment", action="append", required=True, help='"caption=file.wav", in playing order')
    ap.add_argument("--crop-from", type=float, default=0.0)
    ap.add_argument("--note", action="append", default=[], help='"from,to,text", seconds of the uncropped performance')
    args = ap.parse_args()

    segments = []
    for s in args.segment:
        caption, path = s.rsplit("=", 1)
        length, rate = wav_info(path)
        if rate != RATE:
            print(f"warning: {path} is {rate} Hz, resampled to {RATE} (record at {RATE} to avoid it)", file=sys.stderr)
        segments.append((caption, path, length - args.crop_from))
    total = sum(length for _, _, length in segments) + GAP * (len(segments) - 1)

    with tempfile.TemporaryDirectory() as tmp:
        # The segments, a pause between each, as one 32 bit float stereo file.
        inputs = []
        graph = []
        for i, (_, path, _) in enumerate(segments):
            inputs += ["-ss", str(args.crop_from), "-i", path]
            graph.append(f"[{i}:a]aresample={RATE},aformat=sample_fmts=fltp:channel_layouts=stereo[s{i}]")
        pieces = []
        for i in range(len(segments)):
            pieces.append(f"[s{i}]")
            if i < len(segments) - 1:
                graph.append(f"anullsrc=r={RATE}:cl=stereo,atrim=duration={GAP}[g{i}]")
                pieces.append(f"[g{i}]")
        graph.append("".join(pieces) + f"concat=n={len(pieces)}:v=0:a=1[o]")
        joined = f"{tmp}/joined.wav"
        run([
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            *inputs,
            "-filter_complex",
            ";".join(graph),
            "-map",
            "[o]",
            "-c:a",
            "pcm_f32le",
            joined,
        ])

        loudness, peak = measure(joined)
        gain = min(TARGET_LUFS - loudness, MAX_TRUE_PEAK - peak)
        which = "loudness" if TARGET_LUFS - loudness <= MAX_TRUE_PEAK - peak else "true peak"
        print(
            f"joined: {loudness:.1f} LUFS, true peak {peak:.1f} dBTP; fixed gain {gain:+.2f} dB (set by the {which}): "
            f"{loudness + gain:.1f} LUFS, {peak + gain:.1f} dBTP"
        )

        # The video: the caption of each segment while it plays, the clock, the notes.

        def text_file(name, content):
            path = f"{tmp}/{name}.txt"
            with open(path, "w") as f:
                f.write(content)
            return path

        layers = [
            f"drawtext=fontfile={FONT}:textfile={text_file('title', args.title)}:fontsize=26:fontcolor=0xcccccc:x=40:y=18"
        ]
        start = 0.0
        for i, (caption, _, length) in enumerate(segments):
            end = start + length
            enable = f"between(t,{start:.3f},{end:.3f})"
            colour = "white" if i == 0 else "0x7fd4ff"
            layers.append(
                f"drawtext=fontfile={FONT}:textfile={text_file(f'cap{i}', caption)}:fontsize=40:fontcolor={colour}:x=40:y=56:enable='{enable}'"
            )
            clock = text_file(f"clock{i}", "%{eif:trunc(t-" + f"{start:.3f}" + "+" + f"{args.crop_from}" + "):d} s")
            layers.append(
                f"drawtext=fontfile={FONT}:textfile={clock}:fontsize=26:fontcolor=0xcccccc:x=w-120:y=24:enable='{enable}'"
            )
            for j, note in enumerate(args.note):
                a, b, text = note.split(",", 2)
                a = start + float(a) - args.crop_from
                b = start + float(b) - args.crop_from
                layers.append(
                    f"drawtext=fontfile={FONT}:textfile={text_file(f'note{i}_{j}', text)}:fontsize=24:fontcolor=0xffd866:x=40:y=112:"
                    f"enable='between(t,{max(a, start):.3f},{min(b, end):.3f})'"
                )
            start = end + GAP
        vgraph = (
            f"[0:a]volume={gain:.3f}dB:precision=double,asplit[a][b];"
            f"[a]showspectrum=s=960x300:mode=combined:slide=scroll:scale=log:color=intensity:legend=0:fscale=log:win_func=hann[s];"
            f"color=c=0x181a20:s=960x{HEAD}:d={total:.3f}[top];[top][s]vstack,{','.join(layers)}[v]"
        )
        run([
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-i",
            joined,
            "-filter_complex",
            vgraph,
            "-map",
            "[v]",
            "-map",
            "[b]",
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-r",
            "30",
            "-movflags",
            "+faststart",
            "-c:a",
            "aac",
            "-b:a",
            "192k",
            "-ar",
            str(RATE),
            "-t",
            f"{total:.3f}",
            args.out,
        ])

        # What the board will play, against what went in.
        reference = decode(joined, ("-af", f"volume={gain:.3f}dB:precision=double"))
        decoded = decode(args.out)
        n = min(len(reference), len(decoded))
        ref_bands = third_octave_db(reference[:n])
        dec_bands = third_octave_db(decoded[:n])
        worst = max(abs(a[1] - b[1]) for a, b in zip(ref_bands, dec_bands))
        print(
            "mp4 vs source, third-octave band differences (dB): "
            + " ".join(f"{c:.0f}:{b - a:+.2f}" for (c, a), (_, b) in zip(ref_bands, dec_bands))
        )
        mp4_loudness, mp4_peak = measure(args.out)
        print(f"mp4: {mp4_loudness:.1f} LUFS, true peak {mp4_peak:.1f} dBTP, worst band {worst:.2f} dB")
        if worst > BAND_TOLERANCE_DB or mp4_peak > -1.0:
            print(
                "FAIL: the encode changed the sound by more than 1 dB in a band, or peaks over -1 dBTP", file=sys.stderr
            )
            sys.exit(1)


if __name__ == "__main__":
    main()
