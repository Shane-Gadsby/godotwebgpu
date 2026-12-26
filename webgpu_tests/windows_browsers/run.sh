#!/usr/bin/env bash
# Windows browsers (task 984): a WebGL 2 export in the Chrome and Firefox of the Windows 11 VM on this PC, where ANGLE
# turns every shader into HLSL for Microsoft's compiler. Fails on a program that takes over the budget to link, a failed
# link, a lost context, a long main thread stall or a console error. A local tier: the VM is on this PC only
# (its README.md), and it has no graphics card, so it judges compiling and starting, not pixels or frame rates.
#
#   run.sh [--template <webgl template zip>] [--site <exported web folder>] [--browser chrome,firefox]
#          [--extra <folder of .fs.glsl/.vs.glsl>] [--link-budget ms] [--stall-budget ms] [fixture ...]
#
# Without --site it exports every html_ui page of the pixel harness listed in fixtures.txt, and the named fixtures.
# --site shows an export of any other project instead (nothing is then shown but its first screen).
# WIN_VM_DIR points at the VM's folder. The VM is started if it is not running, and then stopped again.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
vm="${WIN_VM_DIR:-/mnt/slow-storage-1/virtual-machines/win11-browser-test}/tools/vm.sh"
[ -x "$vm" ] || { echo "no Windows test VM at $vm (set WIN_VM_DIR)" >&2; exit 66; }
template="$repo/bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip"
site=""
pass=()
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--template) template="$2"; shift ;;
	--site) site="$(realpath "$2")"; shift ;;
	--browser | --extra | --link-budget | --stall-budget) pass+=("$1" "$2"); shift ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
work="$(mktemp -d)"
server="" tunnel="" started=""
cleanup() {
	[ -z "$server" ] || kill "$server" 2>/dev/null || true
	[ -z "$tunnel" ] || kill "$tunnel" 2>/dev/null || true
	[ -z "$started" ] || "$vm" stop >/dev/null || true
	rm -rf "$work"
}
trap cleanup EXIT
if [ -z "$site" ]; then
	[ -f "$template" ] || { echo "no web template at $template" >&2; exit 66; }
	if [ ${#fixtures[@]} -eq 0 ]; then
		mapfile -t fixtures < <(grep -v '^#' "$here/fixtures.txt" | grep -v '^$')
	fi
	node "$repo/modules/html_ui/tests/pixel_web/run.mjs" --template "$template" --renderer webgl --out "$work" --export-only "${fixtures[@]}"
	site="$work/site"
fi
if ! "$vm" status | grep -q ': Up'; then
	started=1
	"$vm" start
fi
port="${WIN_TIER_PORT:-8762}"
node "$here/serve.mjs" "$site" "$port" &
server=$!
sshpass -p tester ssh -N -p 48022 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
	-o ExitOnForwardFailure=yes -R "$port:127.0.0.1:$port" tester@127.0.0.1 &
tunnel=$!
"$vm" restart-browsers # Both browsers keep compiled shaders.
sleep 20
node "$here/run.mjs" --url "http://localhost:$port/index.html" "${pass[@]}" "${fixtures[@]}"
