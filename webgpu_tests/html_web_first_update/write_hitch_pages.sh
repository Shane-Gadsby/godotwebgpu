#!/usr/bin/env bash
# write_hitch_pages.sh <rounds>: task 822, the glyph cache write of a page with many atlas pages (write_hitch_pages.gd). Run
# in a job folder holding, for each variant v in $VARIANTS: exports/<v>/web and editor-<v>; exports/off/web; projects/{on,off}
# (imported; autoloads write_hitch_pages.gd then write_hitch.gd, write_hitch/seconds=9) and nm/playwright-core. The variants
# are run interleaved with the cache off, the order turned by one each round. Native "off" uses the last variant's editor.
set -uo pipefail
B=$PWD; export BENCH_BASE=$B HITCH_MS=9000
S=$B/webgpu_tests/html_web_first_update
VARIANTS=(${VARIANTS:-before after})
export PULSE_SINK=claude_silent XDG_CONFIG_HOME=$B/xdg/c XDG_DATA_HOME=$B/xdg/d XDG_CACHE_HOME=$B/xdg/k
mkdir -p res node_modules "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" && cp -r nm/playwright-core node_modules/
web() { timeout 200 xvfb-run -a -s "-screen 0 1280x800x24" node "$S/write_hitch.mjs" "$B/exports/$1" "res/web-$1-$2.json" > "res/web-$1-$2.log" 2>&1 || echo "FAIL web $1 $2"; }
native() {
	local project=on editor=$B/editor-$1
	[ "$1" = off ] && project=off editor=$B/editor-${VARIANTS[-1]}
	find "$XDG_DATA_HOME" -type d -name html_ui_glyphs -prune -exec rm -r {} + # every run is a first run
	timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" "$editor" --path "$B/projects/$project" --resolution 320x180 > "res/native-$1-$2.log" 2>&1
	sed -n 's/^HITCH //p' "res/native-$1-$2.log" > "res/native-$1-$2.json"
	[ -s "res/native-$1-$2.json" ] || { echo "FAIL native $1 $2"; rm "res/native-$1-$2.json"; }
	# The file the run wrote, for its size.
	[ "$1" = off ] || find "$XDG_DATA_HOME" -name '*.msdfcache' -printf '%s\n' > "res/size-$1-$2.txt"
}
all=("${VARIANTS[@]}" off)
native off 0; rm -f res/native-off-0.json # warm the shader cache
for r in $(seq 1 "$1"); do
	n=${#all[@]}; order=()
	for i in $(seq 0 $((n - 1))); do order+=("${all[$(((i + r) % n))]}"); done
	for v in "${order[@]}"; do web "$v" "$r"; done
	for v in "${order[@]}"; do native "$v" "$r"; done
done
python3 -I "$S/write_hitch_pages_stats.py" res "${VARIANTS[@]}" | tee "${BQ_OUT:-res}/summary.txt"
cp res/*.json res/size-*.txt "${BQ_OUT:-res}/" 2>/dev/null || true
