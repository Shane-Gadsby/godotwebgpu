#!/usr/bin/env bash
# Compatibility renderer, task 865: omni, spot and sun shadow edges follow the soft shadow quality and shadow_blur, and are about
# as wide as Forward+'s. Draws one straight edge per light at every setting, natively, and measures its width.
#
#   run.sh [--binary <godot>] [--out <dir>]
#
# Forward+ is the reference for the sun and the spot light. It draws omni lights into a dual paraboloid map with another texel
# size, so the Compatibility omni edge is held against the Compatibility spot edge instead: a face of its cube has half the
# resolution of the spot's map in the same atlas slot.
# Needs the real card, under Xvfb, under a minute. The pictures are kept in <out>/<renderer>.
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
for renderer in forward_plus mobile gl_compatibility; do
	driver=vulkan
	[ "$renderer" = gl_compatibility ] && driver=opengl3
	mkdir -p "$out/$renderer"
	log="$out/$renderer/log.txt"
	xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method "$renderer" \
			--rendering-driver "$driver" -- --out="$out/$renderer" >"$log" 2>&1 || true
	echo "== $renderer"
	grep -E "^(edge|ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
	grep -q "^RESULT DONE" "$log" || failed=1
	if grep -qE "^(SCRIPT )?ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
done
awk '
	FNR == 1 { file++ }
	$1 == "edge" { key = $2 " " $3 " " $4; if (file == 1) reference[key] = $6; else width[key] = $6 }
	function check(ok, text) { print (ok ? "check ok  " : "check BAD ") text; if (!ok) bad++ }
	function ratio(a, b) { return b > 0 ? a / b : 0 }
	END {
		split("q0 blur1.0,q1 blur1.0,q2 blur1.0,q3 blur1.0,q4 blur1.0,q5 blur1.0,q2 blur2.0,q2 blur0.5", configs, ",")
		for (i = 1; i <= 8; i++) {
			c = configs[i]
			for (j = 1; j <= 2; j++) {
				l = j == 1 ? "sun" : "spot"
				r = ratio(width[l " " c], reference[l " " c])
				check(r > 0.7 && r < 1.25, sprintf("%s %s against Forward+ %.2f", l, c, r))
			}
			r = ratio(width["omni " c], width["spot " c])
			check(r > 1.6 && r < 2.4, sprintf("omni %s against spot %.2f", c, r))
		}
		split("sun,spot,omni", lights, ",")
		for (i = 1; i <= 3; i++) {
			l = lights[i]
			hard = width[l " q0 blur1.0"]; low = width[l " q2 blur1.0"]
			check(width[l " q1 blur1.0"] > hard * 1.5 && low > width[l " q1 blur1.0"] * 1.1 && width[l " q4 blur1.0"] > low * 1.2 &&
					width[l " q5 blur1.0"] > width[l " q4 blur1.0"] * 1.1, l " widens with the quality")
			check(width[l " q2 blur2.0"] > low * 1.5 && width[l " q2 blur0.5"] < low * 0.75, l " follows shadow_blur")
		}
		print bad ? "RESULT FAIL" : "RESULT PASS"
		exit bad > 0
	}' "$out/forward_plus/log.txt" "$out/gl_compatibility/log.txt" || failed=1
exit $failed
