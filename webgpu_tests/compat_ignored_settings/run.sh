#!/usr/bin/env bash
# Settings the Compatibility renderer accepts and ignores must say so once (board task 885), and must say nothing while they
# are left at their defaults or at the level the project setting gave. So must CompositorEffects, which it never runs (898). Opens a window on a hidden display; about 15 seconds.
#
#   run.sh [path to the editor binary]        default: the editor binary in bin/ of this tree
# An editor built before the warnings fails the "set" run, which is how the check was seen to fail.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/project" "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
# 16x, not the 4x a Viewport defaults to, so the control run proves the project's own level is not warned about.
printf '[rendering]\ntextures/default_filters/anisotropic_filtering_level=4\n' > "$work/project/project.godot"
cp "$here/settings.gd" "$work/project/"

run() {
	timeout 120 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method gl_compatibility --rendering-driver opengl3 --script res://settings.gd -- "$1" > "$work/$1.log" 2>&1
	grep -q "^done $1 gl_compatibility$" "$work/$1.log" || { echo "FAIL: the '$1' run did not finish"; tail -20 "$work/$1.log"; exit 1; }
}
run set
run defaults
run compositor
run compositor_late

fail=0
for text in "Texture mipmap bias has no effect" "does not support a per-viewport or run-time anisotropic" \
	"SMAA is only available" "Variable rate shading has no effect"; do
	n="$(grep -c "$text" "$work/set.log")"
	[ "$n" = 1 ] || { echo "FAIL: set: '$text' printed $n times, expected once"; fail=1; }
	grep -q "$text" "$work/defaults.log" && { echo "FAIL: defaults: '$text' printed"; fail=1; }
done
# CompositorEffects (board task 898): one warning, naming the node.
for pair in 'compositor:WorldEnvironment "/root/Effects"' 'compositor_late:Camera3D "/root/Lens"'; do
	log="${pair%%:*}"
	n="$(grep -c "CompositorEffects do not run" "$work/$log.log")"
	[ "$n" = 1 ] || { echo "FAIL: $log: the CompositorEffects warning printed $n times, expected once"; fail=1; }
	grep -qF "${pair#*:} are ignored" "$work/$log.log" || { echo "FAIL: $log: the warning does not name ${pair#*:}"; fail=1; }
done
grep -q "CompositorEffects do not run" "$work/defaults.log" && { echo "FAIL: defaults: the CompositorEffects warning printed"; fail=1; }
# FXAA and debanding (task 895) and FSR sharpness (task 896) are supported, so none may be called ignored.
for text in "Debanding has no effect" "Screen-space AA is only available" "FSR sharpness has no effect"; do
	cat "$work/set.log" "$work/defaults.log" | grep -q "$text" && { echo "FAIL: '$text' printed"; fail=1; }
done
for log in set defaults; do
	grep -q "^dof true ssr false$" "$work/$log.log" || { echo "FAIL: $log: is_dof_blur_supported() (true) or is_ssr_supported() (false) is wrong"; fail=1; }
done
[ $fail = 0 ] && echo "OK: ignored settings warn once, defaults are quiet, the support queries answer"
exit $fail
