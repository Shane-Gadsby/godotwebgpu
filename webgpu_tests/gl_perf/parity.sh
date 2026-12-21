#!/usr/bin/env bash
# Pixel parity of a WebGL 2 template change: exports the parity project (parity_project/, one still frame with most of what the
# Compatibility renderer draws) and the ramp's static scenes from two templates, loads each in real-GPU Chrome and compares
# the screenshots. Exit 0 when the pictures are identical.
#   xvfb-run -a -s "-screen 0 1280x720x24" ./parity.sh <template A zip> <template B zip> <work dir> [editor]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
A="$(realpath "$1")"; B="$(realpath "$2")"; W="$3"; EDITOR="${4:-}"
mkdir -p "$W"; W="$(realpath "$W")"
status=0
scenes=("parity|" "ramp_draws|ramps=draws&fixed_n=300" "ramp_lit|ramps=lit&fixed_n=30" "ramp_fill|ramps=fill&fixed_n=2")
for tag in a b; do
	zip="$A"; [[ $tag == b ]] && zip="$B"
	PROJECT_DIR="$HERE/parity_project" "$HERE/export.sh" "$zip" "$W/parity_$tag" $EDITOR | tail -1
	"$HERE/export.sh" "$zip" "$W/ramp_$tag" $EDITOR | tail -1
done
for s in "${scenes[@]}"; do
	name="${s%%|*}"; q="${s#*|}"
	dir=ramp; [[ $name == parity ]] && { dir=parity; q="fixed_n=1"; }
	for tag in a b; do
		node "$HERE/shot.mjs" --dir "$W/${dir}_$tag/site" --scene "$q" --out "$W/${name}_$tag.png" --wait 3000 || status=1
	done
	echo -n "$name: "
	python3 "$HERE/compare.py" "$W/${name}_a.png" "$W/${name}_b.png" --mask 0,0,640,48 || status=1
done
exit $status
