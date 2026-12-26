#!/usr/bin/env bash
# Compatibility renderer, task 955: an omni or spot light's normal bias moves the receiver as far as Forward+'s does, whatever
# size the receiver's triangles are, and leaves no acne at any soft shadow quality.
#
#   run.sh [--binary <godot>] [--out <dir>]
#
# Forward+ is the reference for the spot light. It draws omni lights into a dual paraboloid map, so for the omni light the floor
# drawn as one quad is held against the same floor finely subdivided, and only loosely against Forward+.
# Needs the real card, under Xvfb, about a minute. The pictures are kept in <out>/<renderer>.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ -n "$out" ] || out="$(mktemp -d)"
mkdir -p "$out"
out="$(realpath "$out")"
project="$out/project"
rm -rf "$project"
cp -r "$here/project" "$project"
export XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
failed=0
for renderer in forward_plus gl_compatibility; do
	driver=vulkan
	[ "$renderer" = gl_compatibility ] && driver=opengl3
	mkdir -p "$out/$renderer"
	log="$out/$renderer/log.txt"
	xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method "$renderer" \
			--rendering-driver "$driver" -- --out="$out/$renderer" >"$log" 2>&1 || true
	echo "== $renderer"
	grep -E "^(ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
	grep -q "^RESULT DONE" "$log" || failed=1
	if grep -qE "^(SCRIPT )?ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
done
awk '
	FNR == 1 { file++ }
	$1 == "shadow" {
		key = $2 " " $3 " " $4 " " $5 " " $6
		if (file == 1) { fd[key] = $8; fe[key] = $10; fw[key] = $12 } else { d[key] = $8; e[key] = $10; w[key] = $12; keys[++n] = key }
	}
	function abs(v) { return v < 0 ? -v : v }
	function check(ok, text) { if (!ok) { print "check BAD " text; bad++ } checked++ }
	END {
		for (i = 1; i <= n; i++) {
			k = keys[i]
			split(k, p, " ")
			if (p[3] == "quad") {
				f = p[1] " " p[2] " fine " p[4] " " p[5]
				# The same floor in one quad or many casts the same shadow.
				check(abs(e[k] - e[f]) <= 2 && abs(w[k] - w[f]) <= 2 && abs(d[k] - d[f]) <= d[f] * 0.02 + 200,
						sprintf("%s against the subdivided floor: darkened %d/%d end %d/%d width %d/%d", k, d[k], d[f], e[k], e[f], w[k], w[f]))
			}
			# Against Forward+: the spot light closely, the omni light (another map shape) loosely. Acne would darken far more.
			t = p[1] == "spot" ? 3 : 20
			check(d[k] <= fd[k] * (p[1] == "spot" ? 1.03 : 1.1) + 500, sprintf("%s darkens %d pixels, Forward+ %d", k, d[k], fd[k]))
			if (p[2] == "side") {
				check(abs(e[k] - fe[k]) <= t, sprintf("%s ends at %d, Forward+ %d", k, e[k], fe[k]))
				check(abs(w[k] - fw[k]) <= t, sprintf("%s is %d wide, Forward+ %d", k, w[k], fw[k]))
			}
		}
		printf "%d checks, %d bad\n", checked, bad
		if (n != 96 || bad) { print "RESULT FAIL"; exit 1 }
		print "RESULT PASS"
	}' "$out/forward_plus/log.txt" "$out/gl_compatibility/log.txt" || failed=1
exit $failed
