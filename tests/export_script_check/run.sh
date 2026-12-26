#!/usr/bin/env bash
# The export's script check (board task 476): a script that does not parse, or preloads something missing, fails the
# export with its file and line, .gd, .gdb and built into a scene alike; turned off in the preset it only warns; a script
# that needs something the preset leaves out warns; a sound project exports. Every copy is a project never opened before,
# with an autoload saved as a UID that two scripts depend on (board task 995: they did not compile on the first export). Headless, four exports at once, ~10 s.
# EDITOR_BIN overrides the editor (it needs gdscript_braces=yes, the default).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
for name in good broken allowed text; do
	cp -r "$(dirname "$0")/project" "$WORK/$name"
done
for name in broken allowed text; do
	printf 'extends Node\n\nfunc f():\n\tvar x = \n' > "$WORK/$name/syntax.gd"
	printf 'extends Node\n\n\nconst SONG = preload("uid://doesnotexist1")\n' > "$WORK/$name/missing_uid.gd"
	printf 'extends Node;\n\nfunc f() {\n\tno_such_function();\n}\n' > "$WORK/$name/braced.gdb"
	printf '[gd_scene format=3]\n\n[sub_resource type="GDScript" id="s"]\nscript/source = "extends Node\n\nvar y: int = \\"text\\"\n"\n\n[node name="N" type="Node"]\nscript = SubResource("s")\n' > "$WORK/$name/built_in.tscn"
done
sed -i 's/^script_export_mode=2/&\nscript_errors_fail_export=false/' "$WORK/allowed/export_presets.cfg"
sed -i 's/^script_export_mode=2/script_export_mode=0/' "$WORK/text/export_presets.cfg"
for name in good broken allowed text; do
	(
		export XDG_CONFIG_HOME="$WORK/$name.config" XDG_DATA_HOME="$WORK/$name.data" XDG_CACHE_HOME="$WORK/$name.cache"
		mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
		code=0
		timeout 120 "$EDITOR" --headless --path "$WORK/$name" --export-pack Linux "$WORK/$name.pck" > "$WORK/$name.log" 2>&1 || code=$?
		echo "$code" > "$WORK/$name.code"
	) &
done
wait
status=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; status=1; fi; }
code() { cat "$WORK/$1.code"; }
says() { grep -qF -- "$2" "$WORK/$1.log"; }
check "a sound project exports" '[[ "$(code good)" == 0 && -s "$WORK/good.pck" ]]'
check "an autoload saved as a UID has its type on a first export" '! grep -qE "Scripts: res://ok/(uses_autoload|child)" "$WORK/good.log"'
check "a preload the preset leaves out is a warning" 'says good "res://ok/uses_left_out.gd: needs res://addons/left_out/tool.gd"'
check "nothing else is reported" '! grep -E "ERROR|WARNING" "$WORK/good.log" | grep -q fine.gd'
for name in broken text; do
	check "$name: a broken project fails the export" '[[ "$(code '$name')" != 0 && ! -s "$WORK/'$name'.pck" ]]'
	check "$name: a syntax error has its file and line" 'says '$name' "res://syntax.gd:4:"'
	check "$name: a preload of a missing UID too" 'says '$name' "res://missing_uid.gd:4:"'
	check "$name: and a .gdb file" 'says '$name' "res://braced.gdb:4:"'
	check "$name: and a script built into a scene" 'says '$name' "res://built_in.tscn::s:3:"'
done
check "turned off in the preset, it exports" '[[ "$(code allowed)" == 0 && -s "$WORK/allowed.pck" ]]'
check "and still lists the errors" 'says allowed "res://missing_uid.gd:4:" && says allowed "res://braced.gdb:4:"'
[[ "$status" == 0 ]] || { echo "--- broken"; grep -E "ERROR|WARNING" "$WORK/broken.log" | cut -c1-200 | head -20; echo "--- good"; grep -E "ERROR|WARNING" "$WORK/good.log" | cut -c1-200 | head; }
exit "$status"
