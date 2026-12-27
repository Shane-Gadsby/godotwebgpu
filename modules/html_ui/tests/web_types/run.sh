#!/bin/bash
# The files `godot --html-ui-web-types` writes (Web-Types for Rider and WebStorm, custom data for VS Code), end to end: the command
# line tool on a fixture project, the JSON schemas of the formats, patterns that compile, the -godot-* properties of
# style/properties.json, the package.json link, and that a second run changes nothing.
#
#   tests/web_types/run.sh [editor binary] [--mutate]
#
# --mutate proves the checks can fail: it breaks the output in four ways (a wrong type, a missing field, a property left out, a
# pattern that does not compile) and expects each to be reported. Needs python3 with the jsonschema package (made in a virtual
# environment under $OUT when it is not installed; that needs the network once). OUT defaults to a new folder under /tmp.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR_BIN="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
MUTATE=0
for a in "$@"; do [ "$a" = "--mutate" ] && MUTATE=1; done
[ "$EDITOR_BIN" = "--mutate" ] && EDITOR_BIN="$ROOT/bin/godot.linuxbsd.editor.x86_64"
OUT="${OUT:-$(mktemp -d /tmp/web_types_test.XXXXXX)}"
PROPS="$ROOT/modules/html_ui/style/properties.json"
fail() { echo "FAIL: $*"; exit 1; }

PY=python3
if ! $PY -c "import jsonschema" 2>/dev/null; then
	$PY -m venv "$OUT/venv" >/dev/null 2>&1 && "$OUT/venv/bin/pip" install -q jsonschema >/dev/null 2>&1 || fail "python3 needs the jsonschema package (pip install jsonschema)"
	PY="$OUT/venv/bin/python"
fi

# A copy of the fixture, so the editor's .godot folder and the package.json are made here and not in the tree.
cp -r "$HERE/project" "$OUT/project"
run() { "$EDITOR_BIN" --headless --path "$OUT/project" "$@" 2>&1; }

echo "== first run"
FIRST="$(run --html-ui-web-types .godot/html_ui/web-types.json --html-ui-custom-data --html-ui-package-json)" || fail "the tool failed: $FIRST"
echo "$FIRST"
for f in .godot/html_ui/web-types.json .godot/html_ui/html-data.json .godot/html_ui/css-data.json package.json; do
	[ -s "$OUT/project/$f" ] || fail "$f was not written"
done
grep -q '"./.godot/html_ui/web-types.json"' "$OUT/project/package.json" || fail "package.json does not link the file"

echo "== second run writes nothing"
SECOND="$(run --html-ui-web-types .godot/html_ui/web-types.json --html-ui-custom-data --html-ui-package-json)" || fail "the second run failed: $SECOND"
echo "$SECOND"
echo "$SECOND" | grep -q "^wrote" && fail "an unchanged project was written again"

echo "== standard output"
STDOUT="$(run --html-ui-web-types -)" || fail "- failed"
# A component's "source" is a path from the folder of the Web-Types file (task 307), which a stream does not have: the file has
# them, standard output has none, and the rest is the same.
printf '%s' "$STDOUT" | $PY -I -c "
import json, sys
piped = json.load(sys.stdin)
written = json.load(open(sys.argv[1]))
elements = written['contributions']['html']['elements']
assert any('source' in e for e in elements), 'the file names no component source'
assert not any('source' in e for e in piped['contributions']['html']['elements']), 'standard output has a source'
for e in elements:
    e.pop('source', None)
assert piped == written, 'they differ by more than the sources'
" "$OUT/project/.godot/html_ui/web-types.json" || fail "standard output and the file differ"

echo "== the fixture's own names"
for needle in '"name": "inventory-slot"' '"name": "godot-slot"' '"name": "bind:text"' '"name": "on:click"' '"name": "-godot-stylebox"' '"name": "-godot-gamepad"' '"name": "-godot-device"' '"name": "-godot-select-text"'; do
	grep -q "$needle" "$OUT/project/.godot/html_ui/web-types.json" || fail "web-types.json lacks $needle"
done
grep -q '"name": "count"' "$OUT/project/.godot/html_ui/web-types.json" || fail "the component's attribute (count) is missing"

echo "== schemas and tables"
$PY -I "$HERE/validate.py" "$OUT/project/.godot/html_ui" "$PROPS" || fail "validation"

if [ "$MUTATE" = 1 ]; then
	echo "== the checks can fail"
	mutate() { # name, python statement on d (the web-types document)
		rm -rf "$OUT/m" && cp -r "$OUT/project/.godot/html_ui" "$OUT/m"
		$PY -I -c "
import json
p='$OUT/m/web-types.json'
d=json.load(open(p))
$2
json.dump(d,open(p,'w'))
"
		if $PY -I "$HERE/validate.py" "$OUT/m" "$PROPS" >/dev/null; then fail "'$1' was not noticed"; else echo "noticed: $1"; fi
	}
	mutate "an element name that is a number" "d['contributions']['html']['elements'][0]['name']=7"
	mutate "no version" "del d['version']"
	mutate "a -godot-* property left out" "d['contributions']['css']['properties']=[x for x in d['contributions']['css']['properties'] if x['name']!='-godot-stylebox']"
	mutate "a pattern that does not compile" "d['contributions']['html']['attributes'][-1]['pattern']='on:('"
fi
echo "PASS ($OUT)"
