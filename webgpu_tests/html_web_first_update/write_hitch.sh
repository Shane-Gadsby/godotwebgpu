#!/usr/bin/env bash
# write_hitch.sh <rounds>: task 806, run in a job folder holding exports/{on,off}/web, projects/{on,off} (imported, the
# same autoload), editor (the binary) and nm/playwright-core. Interleaved pairs, order swapped each round.
set -uo pipefail
B=$PWD; export BENCH_BASE=$B
S=$B/webgpu_tests/html_web_first_update
export PULSE_SINK=claude_silent XDG_CONFIG_HOME=$B/xdg/c XDG_DATA_HOME=$B/xdg/d XDG_CACHE_HOME=$B/xdg/k
mkdir -p res node_modules "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" && cp -r nm/playwright-core node_modules/
web() { timeout 200 xvfb-run -a -s "-screen 0 1280x800x24" node "$S/write_hitch.mjs" "$B/exports/$1" "res/web-$1-$2.json" > "res/web-$1-$2.log" 2>&1 || echo "FAIL web $1 $2"; }
native() {
	find "$XDG_DATA_HOME" -type d -name html_ui_glyphs -prune -exec rm -r {} + # every run is a first run
	timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" "$B/editor" --path "$B/projects/$1" --resolution 320x180 > "res/native-$1-$2.log" 2>&1
	sed -n 's/^HITCH //p' "res/native-$1-$2.log" > "res/native-$1-$2.json"
	[ -s "res/native-$1-$2.json" ] || { echo "FAIL native $1 $2"; rm "res/native-$1-$2.json"; }
}
native off 0; rm -f res/native-off-0.json # warm the shader cache
for r in $(seq 1 "$1"); do
	order="on off"; [ $((r % 2)) = 0 ] && order="off on"
	for v in $order; do web $v $r; done
	for v in $order; do native $v $r; done
done
python3 -I "$S/write_hitch_stats.py" res | tee "${BQ_OUT:-res}/summary.txt"
cp res/*.json "${BQ_OUT:-res}/" 2>/dev/null || true
