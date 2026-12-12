#!/usr/bin/env bash
# Runs inside xvfb-run: records the display when LH_VIDEO is set, and runs the editor.
EDITOR="$1"; WORK="$2"
if [[ -n "${LH_VIDEO:-}" ]]; then
	ffmpeg -loglevel error -y -f x11grab -framerate 15 -video_size "$LH_SIZE" -i "$DISPLAY" -c:v libx264 -pix_fmt yuv420p -crf 24 "$WORK/raw.mp4" &
	REC=$!
fi
timeout 300 "$EDITOR" --editor --path "$WORK/project" --resolution "$LH_SIZE" --position 0,0 --rendering-driver opengl3 2>&1 | grep -E "\[LAYOUT-TEST\]|SCRIPT ERROR|ERROR:"
CODE=${PIPESTATUS[0]}
if [[ -n "${LH_VIDEO:-}" ]]; then
	kill -INT "$REC"; wait "$REC" 2>/dev/null
	ffmpeg -loglevel error -y -i "$WORK/raw.mp4" -c:v libx264 -pix_fmt yuv420p -movflags +faststart "$LH_VIDEO"
fi
exit "$CODE"
