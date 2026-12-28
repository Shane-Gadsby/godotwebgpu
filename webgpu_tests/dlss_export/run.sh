#!/usr/bin/env bash
# DLSS in your own game (export option "dlss/enabled", build-linux.sh --dlss-templates) and the guard that keeps NVIDIA's
# code out of releases (misc/scripts/check_no_nvidia.py). No GPU, no display and nothing of NVIDIA's: the templates and
# libraries are stand-ins made here. About a minute with the editor built.
#   webgpu_tests/dlss_export/run.sh [editor binary]
set -uo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
editor="${1:-$repo/bin/godot.linuxbsd.editor.x86_64}"
guard="$repo/misc/scripts/check_no_nvidia.py"
[[ -x "$editor" ]] || { echo "no editor at $editor"; exit 2; }

work="$(mktemp -d "${TMPDIR:-/tmp}/dlss_export.XXXXXX")"
trap 'rm -rf -- "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
unset GODOT_DLSS_PATH

# A copy of the editor on its own, so that no library beside the built one is found.
mkdir -p "$work/editor"
cp --reflink=auto "$editor" "$work/editor/godot"
editor="$work/editor/godot"

version="$(python3 "$repo/version_fork.py")"
templates="$XDG_DATA_HOME/godot/export_templates/$version"
mkdir -p "$templates" "$work/project"

# Stand-in templates: small ELF files that can be told apart.
for kind in release debug; do
	{ cat /bin/true; echo plain-$kind; } > "$templates/linux_$kind.x86_64"
done

printf '[application]\nconfig/name="dlss"\n[rendering]\nscaling_3d/mode=6\nscaling_3d/dlss_frame_generation=1\n' > "$work/project/project.godot"

echo "something to pack" > "$work/project/data.txt"
preset() { # <dlss/enabled>
	cat > "$work/project/export_presets.cfg" << EOF
[preset.0]
name="Linux"
platform="Linux"
runnable=true
export_filter="all_resources"
include_filter="*.txt"
exclude_filter=""
export_path=""

[preset.0.options]
binary_format/architecture="x86_64"
binary_format/embed_pck=false
texture_format/s3tc_bptc=true
dlss/enabled=$1
EOF
}

failed=0
ok() { echo "PASS  $1"; }
bad() {
	echo "FAIL  $1"
	failed=1
	[[ -f "$work/log" ]] && sed 's/^/      /' "$work/log" | tail -15
}
check() { # <label> <command...>
	local label="$1"
	shift
	if "$@"; then ok "$label"; else bad "$label"; fi
}

export_game() { # <out folder> [--export-debug]
	rm -rf -- "$work/$1"
	mkdir -p "$work/$1"
	timeout 300 "$editor" --headless --path "$work/project" "${2:---export-release}" Linux "$work/$1/game.x86_64" > "$work/log" 2>&1
}
nvidia_files() { find "$work/$1" -name 'libnvidia*' | wc -l; }

# 1. Off: nothing of NVIDIA's, though the project asks for DLSS and the libraries are there to be copied.
mkdir -p "$work/sdk/rel"
echo "stand-in, not NVIDIA's" > "$work/sdk/rel/libnvidia-ngx-dlss.so.0"
export GODOT_DLSS_PATH="$work/sdk"
preset false
export_game off
check "off: exports" test $? -eq 0
check "off: the plain template" cmp -s "$work/off/game.x86_64" "$templates/linux_release.x86_64"
check "off: no libnvidia file" test "$(nvidia_files off)" -eq 0
check "off: says the game falls back" grep -aq 'dlss/enabled" is off' "$work/log"

# 2. On without the DLSS template: fails and names the flag, never the plain template.
preset true
export_game no_template
check "no template: the export fails" test $? -ne 0
check "no template: names the build flag" grep -aqF -- 'build-linux.sh --dlss-templates' "$work/log"
check "no template: nothing exported" test ! -e "$work/no_template/game.x86_64"

for kind in release debug; do
	{ cat /bin/true; echo dlss-$kind; } > "$templates/linux_$kind.x86_64.dlss"
done

# 3. On without the libraries: fails.
unset GODOT_DLSS_PATH
export_game no_libraries
check "no libraries: the export fails" test $? -ne 0
check "no libraries: says so" grep -aq 'runtime libraries (libnvidia-ngx-dlss.so) were not found' "$work/log"
check "no libraries: nothing exported" test ! -e "$work/no_libraries/game.x86_64"

# 4. Only "dev" libraries: never in a release export.
mkdir -p "$work/devsdk"
echo "stand-in" > "$work/devsdk/libnvidia-ngx-dlss.so.0"
export GODOT_DLSS_PATH="$work/devsdk"
export_game dev_only
check "dev libraries: the release export fails" test $? -ne 0
check "dev libraries: nothing exported" test ! -e "$work/dev_only/game.x86_64"

# 5. On, with both: the DLSS template and the rel library.
export GODOT_DLSS_PATH="$work/sdk"
export_game on
check "on: exports" test $? -eq 0
check "on: the DLSS template" cmp -s "$work/on/game.x86_64" "$templates/linux_release.x86_64.dlss"
check "on: the rel library beside the game" cmp -s "$work/on/libnvidia-ngx-dlss.so.0" "$work/sdk/rel/libnvidia-ngx-dlss.so.0"
export_game on_debug --export-debug
check "on, debug: the DLSS debug template" cmp -s "$work/on_debug/game.x86_64" "$templates/linux_debug.x86_64.dlss"

# 6. The guard.
guard_fails() { ! python3 "$guard" "$@" > "$work/log" 2>&1; }
guard_passes() { python3 "$guard" "$@" > "$work/log" 2>&1; }
check "guard: passes an export without DLSS" guard_passes "$work/off"
check "guard: fails an export holding the library" guard_fails "$work/on"
(cd "$work/on" && zip -qr "$work/on.zip" .)
check "guard: fails a zip holding the library" guard_fails "$work/on.zip"
mkdir -p "$work/pack/templates"
{ cat /bin/true; echo NVSDK_NGX_VULKAN_Init; } > "$work/pack/templates/linux_release.x86_64"
(cd "$work/pack" && zip -qr "$work/built_with_dlss.tpz" templates)
check "guard: fails a template built with DLSS under an ordinary name" guard_fails "$work/built_with_dlss.tpz"
(cd "$work/pack" && zip -qr "$work/nested.zip" "$work/built_with_dlss.tpz" && tar -czf "$work/nested.tar.gz" -C "$work" nested.zip)
check "guard: looks inside archives in archives" guard_fails "$work/nested.tar.gz"
cp "$templates/linux_release.x86_64" "$work/linux_release.x86_64.dlss"
check "guard: fails a DLSS template by name" guard_fails "$work/linux_release.x86_64.dlss"
mkdir -p "$work/empty"
check "guard: fails when there is nothing to look at" guard_fails "$work/empty"
check "guard: fails a path that is not there" guard_fails "$work/nowhere.zip"

# 7. build-linux.sh: the .tpz leaves the DLSS templates out, and --dlss-templates is refused without the SDK.
mkdir -p "$work/nosdk"
cp "$repo/build-linux.sh" "$work/nosdk/"
"$work/nosdk/build-linux.sh" --dlss-templates > "$work/log" 2>&1
check "build-linux: refused without the SDK" test $? -ne 0
check "build-linux: says how to get it" grep -q 'install_dlss.py --accept-nvidia-license' "$work/log"
mkdir -p "$work/out/templates"
cp "$templates"/linux_* "$work/out/templates/"
(
	cd "$repo" || exit 1
	ok() { :; }
	warn() { :; }
	die() { exit 1; }
	OUT_DIR="$work/out" VERSION="$version" TPZ_COPY_DIR="$work/absent"
	eval "$(sed -n '/^package_tpz() {/,/^}/p' build-linux.sh)"
	package_tpz
) > "$work/log" 2>&1
listed="$(unzip -l "$work/out/godot-webgpu-export-templates-$version.tpz" 2> /dev/null)"
check "build-linux: the .tpz has the ordinary templates" grep -q 'linux_release.x86_64$' <<< "$listed"
check "build-linux: the .tpz has no DLSS template" test -n "$listed" -a "$(grep -c '\.dlss' <<< "$listed")" -eq 0

[[ $failed -eq 0 ]] && echo "dlss_export: all passed" || echo "dlss_export: FAILED"
exit $failed
