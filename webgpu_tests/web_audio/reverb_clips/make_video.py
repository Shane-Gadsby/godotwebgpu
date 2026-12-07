#!/usr/bin/env python3
"""Turns a room's two clips (reverb off, then on) into one captioned video for the board: a scrolling spectrogram of the
sound, the caption saying what is playing, and the sound itself.

    make_video.py <off.wav> <on.wav> <title> <out.mp4>

title is the first line ("Small room, native"); the second line says reverb off or on. Needs ffmpeg.
"""

import subprocess
import sys
import tempfile
import wave

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
GAP = 0.8  # Seconds of silence between the two.


def length(path):
    with wave.open(path) as w:
        return w.getnframes() / w.getframerate()


def main():
    off, on, title, out = sys.argv[1:5]
    a = length(off)
    b = length(on)
    total = a + GAP + b
    with tempfile.TemporaryDirectory() as tmp:
        joined = f"{tmp}/joined.wav"
        # off, a pause, on, as one 16 bit stereo file.
        subprocess.run(
            [
                "ffmpeg",
                "-y",
                "-loglevel",
                "error",
                "-i",
                off,
                "-f",
                "lavfi",
                "-t",
                str(GAP),
                "-i",
                "anullsrc=r=44100:cl=stereo",
                "-i",
                on,
                "-filter_complex",
                "[0:a]aresample=44100[a];[1:a]aformat=sample_rates=44100:channel_layouts=stereo[g];[2:a]aresample=44100[c];[a][g][c]concat=n=3:v=0:a=1[o]",
                "-map",
                "[o]",
                "-c:a",
                "pcm_s16le",
                joined,
            ],
            check=True,
        )
        caption_off = (
            f"drawtext=fontfile={FONT}:text='REVERB OFF':fontsize=44:fontcolor=white:x=40:y=70:enable='lt(t,{a})'"
        )
        caption_on = f"drawtext=fontfile={FONT}:text='REVERB ON':fontsize=44:fontcolor=0x7fd4ff:x=40:y=70:enable='gte(t,{a + GAP})'"
        head = f"drawtext=fontfile={FONT}:text='{title}':fontsize=28:fontcolor=0xcccccc:x=40:y=24"
        graph = (
            f"[0:a]showspectrum=s=960x300:mode=combined:slide=scroll:scale=log:color=intensity:legend=0:fscale=log:win_func=hann[s];"
            f"color=c=0x181a20:s=960x120:d={total}[top];[top][s]vstack,{head},{caption_off},{caption_on}[v]"
        )
        subprocess.run(
            [
                "ffmpeg",
                "-y",
                "-loglevel",
                "error",
                "-i",
                joined,
                "-filter_complex",
                graph,
                "-map",
                "[v]",
                "-map",
                "0:a",
                "-c:v",
                "libx264",
                "-pix_fmt",
                "yuv420p",
                "-r",
                "30",
                "-c:a",
                "aac",
                "-b:a",
                "128k",
                "-t",
                str(total),
                out,
            ],
            check=True,
        )


if __name__ == "__main__":
    main()
