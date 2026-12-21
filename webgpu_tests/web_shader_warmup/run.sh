#!/usr/bin/env bash
# "Compile shaders while loading" natively (board task 382): the fixture (make_project.py) is played with the Compatibility
# renderer three times under Xvfb, with the on-disk shader cache off, and the checks are
#   1. a plain run hitches as effects first appear, and a run with --gl-shader-record (the same, plus the list) shows how many
#      programs that is: more than 20 compiled on the spot while it plays,
#   2. the recording writes a list,
#   3. a run with --gl-shader-warmup <that list> compiles none on the spot and has fewer and shorter hitches.
# It needs an editor with OpenGL, no browser and no GPU (llvmpipe is enough; ~1 min). The browser side (load time, hitches in
# Chrome and Firefox, the videos) is run_browser.mjs, driven by export.sh.
# Usage: [MUTATE=1] OUT=<scratch folder> run.sh [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${OUT:?set OUT to a scratch folder}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$GODOT" ]] || { echo "run.sh: $GODOT not found (build it first)"; exit 1; }
source "$HERE/../lib/silent.sh"

P="$OUT/project"
rm -rf "$P" "$OUT/xdg"
mkdir -p "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache"
python3 -I "$HERE/make_project.py" "$P" || exit 1

play() { # <log> <args...>
	local log="$1"
	shift
	XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$P" --rendering-driver opengl3 --audio-driver Dummy "$@" > "$log" 2>&1
}
field() { python3 -I - "$1" "$2" <<'PY'
import json, sys
for line in open(sys.argv[1]):
    if line.startswith("RESULT "):
        print(json.loads(line[7:])[sys.argv[2]])
        break
PY
}
on_the_spot() { sed -n 's/.*compiled on the spot while the game ran: \([0-9]*\),.*/\1/p' "$1" | tail -1; }

play "$OUT/plain.log"
play "$OUT/record.log" --gl-shader-record "$OUT/run.glshaders"
[[ -s "$OUT/run.glshaders" ]] || { echo "FAIL: the recording run wrote no list ($OUT/record.log)"; exit 1; }
# MUTATE=1 leaves the list out of the last run, to show the checks can fail.
if [[ "${MUTATE:-0}" == 1 ]]; then play "$OUT/warm.log" --gl-shader-record "$OUT/mutated.glshaders"; else play "$OUT/warm.log" --gl-shader-warmup "$OUT/run.glshaders"; fi

fail=0
check() { # <ok> <text>
	if [[ "$1" == 1 ]]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi
}
plain_spot=$(on_the_spot "$OUT/record.log") # a plain run prints no summary; the recording run compiles the same ones
warm_spot=$(on_the_spot "$OUT/warm.log")
plain_h=$(field "$OUT/plain.log" hitches)
warm_h=$(field "$OUT/warm.log" hitches)
plain_x=$(field "$OUT/plain.log" hitch_excess_ms)
warm_x=$(field "$OUT/warm.log" hitch_excess_ms)
echo "plain: ${plain_spot:-?} programs on the spot, $plain_h hitches (+$plain_x ms)"
echo "warm:  ${warm_spot:-?} programs on the spot, $warm_h hitches (+$warm_x ms)"
check "$([[ "${plain_spot:-0}" -gt 20 ]] && echo 1 || echo 0)" "a plain run compiles more than 20 programs while it plays"
check "$([[ "${warm_spot:-1}" -eq 0 ]] && echo 1 || echo 0)" "a run that took the list compiles none on the spot"
check "$(python3 -I -c "import sys; print(1 if float('$warm_h') < float('$plain_h') and float('$warm_x') < float('$plain_x') / 2 else 0)")" "its hitches are fewer and at most half as long"
exit $fail
