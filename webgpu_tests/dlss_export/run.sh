#!/usr/bin/env bash
# DLSS in your own game (export option "dlss/enabled" of the Linux and Windows presets, build-linux.sh --dlss-templates and
# --dlss-windows-templates) and the guard that keeps NVIDIA's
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
nvidia_files() { find "$work/$1" \( -iname '*nvidia*' -o -iname 'nvngx*' -o -name 'godot_dlss_ngx*' \) | wc -l; }

# 1. Off: nothing of NVIDIA's, though the project asks for DLSS and the libraries are there to be copied.
mkdir -p "$work/sdk/rel"
echo "stand-in, not NVIDIA's" > "$work/sdk/rel/libnvidia-ngx-dlss.so.0"
echo "stand-in, not NVIDIA's (Windows)" > "$work/sdk/rel/nvngx_dlss.dll"
echo "stand-in licence" > "$work/sdk/NVIDIA-DLSS-LICENSE.txt"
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
check "on: NVIDIA's licence beside the game" cmp -s "$work/on/NVIDIA-DLSS-LICENSE.txt" "$work/sdk/NVIDIA-DLSS-LICENSE.txt"
check "on: no Windows library in a Linux export" test ! -e "$work/on/nvngx_dlss.dll"
mv "$work/sdk/NVIDIA-DLSS-LICENSE.txt" "$work/licence.aside"
export_game no_licence
check "no licence text: the export fails" test $? -ne 0
check "no licence text: says so" grep -aq 'licence text' "$work/log"
mv "$work/licence.aside" "$work/sdk/NVIDIA-DLSS-LICENSE.txt"
export_game on_debug --export-debug
check "on, debug: the DLSS debug template" cmp -s "$work/on_debug/game.x86_64" "$templates/linux_debug.x86_64.dlss"

# 6. Windows, exported from here. Stand-in templates again: the "MinGW" ones name the shim DLL in them, as the real
# ones do in their import table, and the "MSVC" ones do not.
for kind in release debug; do
	{ printf 'MZ'; echo "plain-$kind"; } > "$templates/windows_${kind}_x86_64.exe"
done
windows_preset() { # <dlss/enabled> [architecture]
	cat > "$work/project/export_presets.cfg" << EOF
[preset.0]
name="Windows"
platform="Windows Desktop"
runnable=true
export_filter="all_resources"
include_filter="*.txt"
exclude_filter=""
export_path=""

[preset.0.options]
binary_format/architecture="${2:-x86_64}"
binary_format/embed_pck=false
texture_format/s3tc_bptc=true
application/modify_resources=false
dlss/enabled=$1
EOF
}
export_windows() { # <out folder> [--export-debug]
	rm -rf -- "$work/$1"
	mkdir -p "$work/$1"
	timeout 300 "$editor" --headless --path "$work/project" "${2:---export-release}" "Windows" "$work/$1/game.exe" > "$work/log" 2>&1
}

windows_preset false
export_windows w_off
check "Windows off: exports" test $? -eq 0
check "Windows off: the plain template" cmp -s "$work/w_off/game.exe" "$templates/windows_release_x86_64.exe"
check "Windows off: nothing of NVIDIA's" test "$(nvidia_files w_off)" -eq 0

windows_preset true
export_windows w_no_template
check "Windows, no template: the export fails" test $? -ne 0
check "Windows, no template: names the template" grep -aq 'windows_release_x86_64.dlss.exe' "$work/log"
check "Windows, no template: names both build switches" grep -aq 'dlss-windows-templates.*DlssTemplates' "$work/log"
check "Windows, no template: nothing exported" test ! -e "$work/w_no_template/game.exe"

for kind in release debug; do
	{ printf 'MZ'; echo "dlss-$kind"; } > "$templates/windows_${kind}_x86_64.dlss.exe"
	{ printf 'MZ'; echo "console-$kind"; } > "$templates/windows_${kind}_x86_64.dlss_console.exe"
done

mv "$work/sdk/rel/nvngx_dlss.dll" "$work/dll.aside"
export_windows w_no_libraries
check "Windows, only Linux libraries: the export fails" test $? -ne 0
check "Windows, only Linux libraries: names the DLL" grep -aq 'runtime libraries (nvngx_dlss.dll) were not found' "$work/log"
mv "$work/dll.aside" "$work/sdk/rel/nvngx_dlss.dll"

echo "stand-in" > "$work/devsdk/nvngx_dlss.dll"
GODOT_DLSS_PATH="$work/devsdk" export_windows w_dev_only
check "Windows, dev libraries: the release export fails" test $? -ne 0
check "Windows, dev libraries: says they must not be shipped" grep -aq 'must not be shipped' "$work/log"

windows_preset true arm64
export_windows w_arm64
check "Windows, arm64: the export fails" test $? -ne 0
check "Windows, arm64: says x86_64 only" grep -aq 'DLSS runs on x86_64 Windows only' "$work/log"

windows_preset true
export_windows w_on
check "Windows on: exports" test $? -eq 0
check "Windows on: the DLSS template" cmp -s "$work/w_on/game.exe" "$templates/windows_release_x86_64.dlss.exe"
check "Windows on: the rel DLL beside the game" cmp -s "$work/w_on/nvngx_dlss.dll" "$work/sdk/rel/nvngx_dlss.dll"
check "Windows on: NVIDIA's licence beside the game" cmp -s "$work/w_on/NVIDIA-DLSS-LICENSE.txt" "$work/sdk/NVIDIA-DLSS-LICENSE.txt"
check "Windows on: no Linux library" test ! -e "$work/w_on/libnvidia-ngx-dlss.so.0"
check "Windows on: no shim for a template that does not load it" test ! -e "$work/w_on/godot_dlss_ngx.dll"
export_windows w_on_debug --export-debug
check "Windows on, debug: the DLSS debug template" cmp -s "$work/w_on_debug/game.exe" "$templates/windows_debug_x86_64.dlss.exe"
check "Windows on, debug: its console wrapper" cmp -s "$work/w_on_debug/game.console.exe" "$templates/windows_debug_x86_64.dlss_console.exe"

echo "import godot_dlss_ngx.dll" >> "$templates/windows_release_x86_64.dlss.exe"
export_windows w_no_shim
check "Windows, MinGW template without its shim: the export fails" test $? -ne 0
check "Windows, MinGW template without its shim: says so" grep -aq 'loads "godot_dlss_ngx.dll", which is not beside it' "$work/log"
{ printf 'MZ'; echo "shim NVSDK_NGX"; } > "$templates/godot_dlss_ngx.dll"
export_windows w_shim
check "Windows, MinGW template: exports" test $? -eq 0
check "Windows, MinGW template: the shim beside the game" cmp -s "$work/w_shim/godot_dlss_ngx.dll" "$templates/godot_dlss_ngx.dll"

printf '[rendering]\nrendering_device/driver.windows="d3d12"\n' >> "$work/project/project.godot"
export_windows w_d3d12
check "Windows, Direct3D 12 project: warns that DLSS needs Vulkan" grep -aq 'DLSS runs on the Vulkan driver only' "$work/log"

# 7. The guard.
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
check "guard: passes a Windows export without DLSS" guard_passes "$work/w_off"
check "guard: fails a Windows export with DLSS" guard_fails "$work/w_on"
# Every new file name, each on its own and holding nothing that would give it away otherwise.
for name in nvngx_dlss.dll nvngx_dlssd.dll nvngx_dlssg.dll nvsdk_ngx_s.lib nvsdk_ngx_d.lib godot_dlss_ngx.dll godot_dlss_ngx.lib \
	NVIDIA-DLSS-LICENSE.txt windows_release_x86_64.dlss.exe windows_debug_x86_64.dlss.exe windows_release_x86_64.dlss_console.exe \
	godot.windows.template_release.x86_64.dlss.exe godot.windows.template_release.x86_64.dlss.console.exe; do
	mkdir -p "$work/names/$name.d"
	echo "harmless" > "$work/names/$name.d/$name"
	(cd "$work/names/$name.d" && zip -q "$work/names/$name.zip" "$name")
	check "guard: fails $name by name" guard_fails "$work/names/$name.d"
	check "guard: fails $name in a zip" guard_fails "$work/names/$name.zip"
done
mkdir -p "$work/names/ordinary"
for name in windows_release_x86_64.exe windows_debug_x86_64_console.exe godot_dlss_export.txt; do
	echo "harmless" > "$work/names/ordinary/$name"
done
check "guard: passes the ordinary Windows names" guard_passes "$work/names/ordinary"
{ printf 'MZ'; echo NVSDK_NGX_VULKAN_Init; } > "$work/names/ordinary/windows_release_x86_64.exe"
check "guard: fails a Windows binary built with DLSS under an ordinary name" guard_fails "$work/names/ordinary"

# 8. build-linux.sh: the .tpz leaves the DLSS templates out, and --dlss-templates is refused without the SDK.
mkdir -p "$work/nosdk"
cp "$repo/build-linux.sh" "$work/nosdk/"
"$work/nosdk/build-linux.sh" --dlss-templates > "$work/log" 2>&1
check "build-linux: refused without the SDK" test $? -ne 0
check "build-linux: says how to get it" grep -q 'install_dlss.py --accept-nvidia-license' "$work/log"
"$work/nosdk/build-linux.sh" --dlss-windows-templates > "$work/log" 2>&1
check "build-linux: Windows templates refused without the SDK" test $? -ne 0
check "build-linux: says how to get the Windows one" grep -q 'install_dlss.py --accept-nvidia-license --platform windows' "$work/log"
mkdir -p "$work/out/templates"
cp "$templates"/linux_* "$templates"/windows_* "$templates"/godot_dlss_ngx.dll "$work/out/templates/"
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
check "build-linux: the .tpz has the ordinary Windows template" grep -q 'windows_release_x86_64.exe$' <<< "$listed"
check "build-linux: the .tpz has no shim DLL" test "$(grep -c 'godot_dlss_ngx' <<< "$listed")" -eq 0

# 9. install_dlss.py: an existing Linux install stays valid, and each platform is recorded apart. No download: the
# licence is not accepted here.
mkdir -p "$work/deps/misc/scripts" "$work/deps/bin/build_deps/dlss"
cp "$repo/misc/scripts/install_dlss.py" "$work/deps/misc/scripts/"
tag="$(sed -n 's/^DLSS_TAG = "\(.*\)"$/\1/p' "$repo/misc/scripts/install_dlss.py")"
echo -n "$tag" > "$work/deps/bin/build_deps/dlss/version"
install() { (cd "$work/deps" && env -u DLSS_ACCEPT_NVIDIA_LICENSE -u LOCALAPPDATA python3 misc/scripts/install_dlss.py "$@") > "$work/log" 2>&1; }
check "install_dlss: the Linux install from before still counts" install
check "install_dlss: Windows asks for the licence" test "$(install --platform windows; echo $?)" -eq 1
check "install_dlss: the Linux record is left alone" test "$(cat "$work/deps/bin/build_deps/dlss/version")" = "$tag"
echo -n "$tag" > "$work/deps/bin/build_deps/dlss/version_windows"
check "install_dlss: both installed" install --platform all

[[ $failed -eq 0 ]] && echo "dlss_export: all passed" || echo "dlss_export: FAILED"
exit $failed
