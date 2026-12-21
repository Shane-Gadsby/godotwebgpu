#!/usr/bin/env bash
# The phase 6 lighting environment's cost in a WebGPU export (board task 543), on a machine with a GPU: Chrome headed under Xvfb on the real
# adapter, uncapped (no frame rate limit, no vsync), 1920x1080, rows interleaved and repeated. The export is the bench project (main.gd)
# exported with this tree's editor and nothreads template; the row's arguments go into a copy of index.html's GODOT_CONFIG args.
#   EXPORT=<export dir> REPS=3 ./run_media_web.sh [out.txt]
# The page prints RESULT through console.log; Chrome's own log carries it to stderr. frame_ms is the metric (the web has no GPU time).
set -u
EXPORT="${EXPORT:?}"; REPS="${REPS:-3}"; OUT="${1:-/dev/stdout}"
W="$(mktemp -d)"; PIDS=()
cleanup() { for p in "${PIDS[@]}"; do kill "$p" 2>/dev/null; done; rm -rf "$W"; }
trap cleanup EXIT
cp -r "$EXPORT" "$W/site"
ROWS=(
	"15 1 60 0 2 1 0 none"
	"15 1 60 0 2 1 0 off"
	"15 1 60 0 2 1 0 offv"
	"15 1 60 0 2 1 0 ao"
	"15 1 60 0 2 1 0 beam"
	"15 1 60 0 2 1 0 dust"
	"15 1 60 0 2 1 0 both"
)
(cd "$W/site" && exec python3 -m http.server 18543 --bind 127.0.0.1 >/dev/null 2>&1) & PIDS+=($!)
sleep 1
run() { # row...
	local args="" a
	for a in "$@"; do args="$args,\"$a\""; done
	local name="r_${*// /_}.html"
	sed "s|\"args\":\[\]|\"args\":[\"--\"$args]|" "$W/site/index.html" > "$W/site/$name"
	local log="$W/chrome.log"; : > "$log"
	setsid xvfb-run -a -s "-screen 0 1920x1080x24" google-chrome --user-data-dir="$W/profile" --no-first-run --no-default-browser-check \
		--enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan --ignore-gpu-blocklist \
		--disable-background-timer-throttling --disable-renderer-backgrounding --disable-backgrounding-occluded-windows \
		--disable-frame-rate-limit --disable-gpu-vsync --window-size=1920,1080 --enable-logging=stderr --v=0 \
		--app="http://127.0.0.1:18543/$name" > "$log" 2>&1 &
	local pid=$!
	for _ in $(seq 150); do grep -q 'RESULT' "$log" && break; sleep 1; done
	local line; line="$(grep -o 'RESULT[^"]*' "$log" | head -1)"
	# Stop what this run started: setsid made the xvfb-run its own process group, which holds Xvfb and Chrome.
	kill -- "-$pid" 2>/dev/null; sleep 2; kill -9 -- "-$pid" 2>/dev/null; wait "$pid" 2>/dev/null
	echo "web | $* | ${line:-NO RESULT}" >> "$OUT"
}
for rep in $(seq "$REPS"); do
	for row in "${ROWS[@]}"; do run $row; done
done
