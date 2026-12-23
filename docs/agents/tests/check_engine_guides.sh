#!/usr/bin/env bash
# Checks the engine agent guides in docs/agents against the engine: the `res://run/` code blocks run headless, the
# `check` blocks compile, and every class, member, project setting and default in a `check:` list is true.
# Usage: docs/agents/tests/check_engine_guides.sh [editor binary]
#   GUIDES="a.md b.md"  checks only those files (default: the five engine guides)
#   --self-test         also proves the checker fails on a misspelt API name, a wrong default and a misspelt call
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
self_test=0
args=()
for a in "$@"; do if [ "$a" = "--self-test" ]; then self_test=1; else args+=("$a"); fi; done
editor="$(realpath "${args[0]:-$root/bin/godot.linuxbsd.editor.x86_64}")"
default_guides="Box3D-Agent-Guide.md Braced-GDScript-Agent-Guide.md MetaHuman-Agent-Guide.md Engine-Additions-Agent-Guide.md Editor-Changes-Agent-Guide.md Dialogue-Agent-Guide.md"
[ -x "$editor" ] || { echo "no editor binary at $editor"; exit 2; }
# Keep this run's sound off the speakers when the helper exists.
[ -f "$root/webgpu_tests/lib/silent.sh" ] && source "$root/webgpu_tests/lib/silent.sh"

run_all() { # <guides directory> <label>; prints the failures, returns 1 when there are any
	local dir="$1" label="$2" work failed=0 files=() g log code
	work="$(mktemp -d)"
	export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
	for g in ${GUIDES:-$default_guides}; do [ -f "$dir/$g" ] && files+=("$dir/$g"); done
	[ "${#files[@]}" -gt 0 ] || { echo "no guides found in $dir"; rm -rf "$work"; return 1; }
	local project="$work/project"
	python3 -I "$here/extract_engine.py" "$project" "${files[@]}" || { rm -rf "$work"; return 1; }
	cp "$here/check_engine_guides.gd" "$project/check_guides.gd"
	log="$work/log"
	timeout 120 "$editor" --headless --no-header --path "$project" --import >/dev/null 2>&1 || true
	for g in "check_guides.gd"; do
		code=0
		timeout 40 "$editor" --headless --no-header --path "$project" -s "res://$g" >"$log" 2>&1 || code=$?
		if [ "$code" -ne 0 ] || grep -q "SCRIPT ERROR\|Parse Error" "$log"; then
			failed=1
			echo "FAIL $label: names, defaults and code blocks (exit $code)"
			grep -v "^Orphan\|^Godot Engine\|^$" "$log" | head -40 | sed 's/^/    /'
		else
			echo "ok   $label: $(grep '^guides:' "$log")"
		fi
	done
	while IFS=$'\t' read -r guide script; do
		code=0
		timeout 40 "$editor" --headless --no-header --verbose --path "$project" -s "res://$script" >"$log" 2>&1 || code=$?
		if [ "$code" -ne 0 ] || grep -q "SCRIPT ERROR\|Parse Error\|^FAIL" "$log"; then
			failed=1
			echo "FAIL $label: $guide $script (exit $code)"
			grep -v "^Orphan\|^Godot Engine\|^$" "$log" | grep "FAIL\|ERROR\|exit\|Error" | head -20 | sed 's/^/    /'
		elif [[ "$script" == run/box3d_* ]] && ! grep -q "Box3D Physics .* initialized" "$log"; then
			failed=1
			echo "FAIL $label: $script ran, but not on Box3D"
		else
			echo "ok   $label: $guide $script"
		fi
	done < <(python3 -I -c "import json,sys; [print(g+'\t'+s) for g,s in json.load(open(sys.argv[1]))['run']]" "$project/guides.json")
	rm -rf "$work"
	return "$failed"
}

if [ "$self_test" -eq 0 ]; then
	run_all "$root/docs/agents" "guides"
	exit $?
fi

# Self-test: break a copy of every guide in three ways and require each break to be found.
status=0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mutate() { # <name> <python code that edits the variable s>
	mkdir -p "$tmp/$1"
	for g in ${GUIDES:-$default_guides}; do
		[ -f "$root/docs/agents/$g" ] || continue
		python3 -I - "$root/docs/agents/$g" "$tmp/$1/$g" <<PY
import re, sys
s = open(sys.argv[1], encoding="utf-8").read()
$2
open(sys.argv[2], "w", encoding="utf-8").write(s)
PY
	done
}
mutate typo 's = re.sub(r"(<!-- check:api -->\n\x60[^\x60]+\x60 \x60[^\x60]+)\x60", lambda m: m.group(1) + "Typo\x60", s, count=1)'
mutate default 's = re.sub(r"(<!-- check:settings -->\n\x60[^\x60]+\x60 = \x60)[^\x60]+\x60", lambda m: m.group(1) + "98765\x60", s, count=1)'
mutate call 'm = re.search(r"^\x60\x60\x60(?:gdscript|gdb) (?:res://run/\S+|check)\n(.*?)^\x60\x60\x60$", s, re.M | re.S)
if m:
    body = m.group(1)
    new = re.sub(r"\.([a-z_]+)\(", lambda n: "." + n.group(1) + "_typo(", body, count=1)
    s = s[:m.start(1)] + new + s[m.end(1):]'
for kind in typo default call; do
	if run_all "$tmp/$kind" "self-test $kind" >"$tmp/$kind.out" 2>&1; then
		echo "SELF-TEST FAIL: a broken guide ($kind) passed"
		status=1
	else
		echo "ok   self-test $kind: the broken guide was rejected ($(grep -c '^FAIL' "$tmp/$kind.out") failing check(s))"
	fi
done
run_all "$root/docs/agents" "guides" || status=1
exit "$status"
