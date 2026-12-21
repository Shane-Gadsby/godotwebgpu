#!/usr/bin/env bash
# HtmlPointer3D driven by OpenXR actions and the hand-tracking pinch, against Monado's simulated devices (board task 237): no headset.
# Monado runs inside the Godot process (its OpenXR runtime library, the "remote" driver for the devices, the null compositor);
# project/main.gd plays the person through the driver's socket and reads back what the page saw. Windowed under Xvfb on Vulkan.
#   run.sh [<editor binary>]   MONADO=<install folder> (default /mnt/109313D2109313D2/applications/monado/install)
#   MUTATE=button|scroll|pinch breaks one wire on purpose and passes only if that run FAILS in the check it should (--mutants runs all
#   three). KEEP=<folder> keeps the log. About 30 s a run.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
source "$root/webgpu_tests/lib/silent.sh"
monado="${MONADO:-/mnt/109313D2109313D2/applications/monado/install}"
manifest="$monado/share/openxr/1/openxr_monado.json"
[ -f "$manifest" ] || { echo "no Monado runtime at $manifest (build it: webgpu_tests/README.md, html_pointer_3d_xr)"; exit 1; }

if [ "${1:-}" = "--mutants" ]; then
	shift
	status=0
	for m in button scroll pinch; do
		MUTATE=$m "$0" "$@" || status=1
	done
	exit $status
fi
editor="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"

scratch="$(mktemp -d)"
trap 'rm -r "$scratch"' EXIT
export XDG_CONFIG_HOME="$scratch/config" XDG_DATA_HOME="$scratch/data" XDG_CACHE_HOME="$scratch/cache"
mkdir -p "$XDG_CONFIG_HOME/monado"
port=$((20000 + RANDOM % 20000))
echo "{\"remote\":{\"version\":0,\"port\":$port,\"view_count\":2}}" >"$XDG_CONFIG_HOME/monado/config_v0.json"
# The runtime is chosen for this process only: nothing is registered as the system's active OpenXR runtime.
export XR_RUNTIME_JSON="$manifest" XRT_COMPOSITOR_NULL=1 P_OVERRIDE_ACTIVE_CONFIG=remote MONADO_REMOTE_PORT="$port"

# On a copy, so the import cache (.godot) never lands in the tree.
cp -r "$here/project" "$scratch/project"
"$editor" --headless --path "$scratch/project" --import >/dev/null 2>&1
log="$scratch/run.log"
xvfb-run -a -s "-screen 0 1280x720x24" timeout 150 "$editor" --path "$scratch/project" --xr-mode on --audio-driver Dummy --resolution 1280x720 >"$log" 2>&1
code=$?
[ -n "${KEEP:-}" ] && mkdir -p "$KEEP" && cp "$log" "$KEEP/run${MUTATE:+_$MUTATE}.log"
grep "^XRPTR " "$log"
mutate="${MUTATE:-}"
if [ -z "$mutate" ]; then
	if [ "$code" = 0 ] && grep -q "^XRPTR done 0 failed" "$log"; then
		echo "html_pointer_3d_xr: PASS ($(grep -c ' PASS ' "$log") checks)"
		exit 0
	fi
	echo "html_pointer_3d_xr: FAIL (exit $code)"
	grep "SCRIPT ERROR\|ERROR" "$log" | head -10
	exit 1
fi
# A mutant has to fail, and in the check that depends on the wire it broke.
case "$mutate" in
	button) want="the trigger clicks the button" ;;
	scroll) want="the thumbstick scrolls the list down" ;;
	pinch) want="a pinch clicks the button" ;;
esac
if [ "$code" != 0 ] && grep -q "^XRPTR $want FAIL" "$log"; then
	echo "mutant $mutate: failed in \"$want\" as it should"
	exit 0
fi
echo "mutant $mutate: DID NOT FAIL where expected (exit $code)"
exit 1
