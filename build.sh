#!/usr/bin/env bash
# build.sh — Interactive build menu for Godot WebGPU.
#
# Builds the editor and/or export templates for the host platform, web
# (WebGPU), Windows, and macOS, and copies the resulting artifacts into
# builds/<version>/<target>/.
#
# Windows and macOS builds are cross-compiled from Linux (or from macOS, for
# Windows) and require extra toolchains:
#   - Windows: mingw-w64 (x86_64-w64-mingw32-gcc on PATH)
#   - macOS:   osxcross (OSXCROSS_ROOT set, its bin/ on PATH) — not needed
#              when already running on macOS natively
#
# Templates (option 2/3/10) always rebuild bin/wgsl_convert_cli first and
# force-delete drivers/webgpu/wgsl_precompiled.gen.h before the SCons web
# build. Both are necessary for "latest changes" to actually reach the
# output: wgsl_precompile.py (run by every `webgpu=yes` SCons build) shells
# out to wgsl_convert_cli to precompile every built-in engine shader's WGSL,
# but SCons's own Depends() for the generated table it produces only names
# wgsl_precompile.py itself — not wgsl_convert_cli's binary, spirv_preprocess.cpp,
# spirv_cross_wrapper.cpp, or any vendored thirdparty/spirv-cross-wgsl source — so an incremental
# build would otherwise silently keep serving stale WGSL from whatever
# wgsl_convert_cli last happened to produce.
#
# Every RELEASE template (web, Windows, macOS) is built with link-time optimisation (production=yes), as upstream's own
# release templates are (board task 529: a native template is smaller and a game uses about 10 MB less memory; a web one
# grows about 3%). It makes
# the link slow, so `./build.sh --no-lto` (or RELEASE_LTO=no) builds them without it while iterating. Debug templates and
# the editor never use it. The macOS one is ThinLTO (lto=thin: production=yes alone leaves it off there).
#
# Usage: ./build.sh [--skip-webgl] [--no-lto]
#
# Env overrides:
#   JOBS=N            parallel build jobs (default: nproc)
#   EMSDK_DIR=path    Emscripten SDK location (default: ~/emsdk)
#   OSXCROSS_ROOT=path  osxcross install location (default: ~/osxcross;
#                       required for macOS cross-builds when not running
#                       natively on macOS)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$REPO_ROOT"

# shellcheck source=misc/scripts/ccache_env.sh
source misc/scripts/ccache_env.sh

JOBS="${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
EMSDK_DIR="${EMSDK_DIR:-$HOME/emsdk}"

case "$(uname -s)" in
	Linux) HOST_PLATFORM="linuxbsd" ;;
	Darwin) HOST_PLATFORM="macos" ;;
	*)
		echo "Unsupported host platform: $(uname -s)" >&2
		exit 1
		;;
esac

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[0;33m'
BOLD='\033[1m'
NC='\033[0m'

# Derive the export-template-style version string (e.g. "4.7.2.stable",
# or "4.7.stable" when patch is 0) from version.py, the same way Godot
# names its export_templates directories.
get_version() {
	# <x.y[.z]>.<status>.webgpu: version_fork.py, the one place that spells it.
	python3 "$REPO_ROOT/version_fork.py"
}

VERSION="$(get_version)"
OUT_DIR="$REPO_ROOT/builds/$VERSION"

# Packages $OUT_DIR/templates/, where every platform's templates go, into a
# single .tpz -- the format Godot's Export Template Manager
# (editor/export/export_template_manager.cpp's _tpz_file_selected) expects:
# a zip containing one "templates/" directory holding version.txt (the raw
# version string) alongside every template file, flattened. Re-running this
# after building more platforms/targets just repackages the current state,
# so it's safe to call after each individual template build. No-ops if no
# template dir exists yet.
package_tpz() {
	if ! command -v zip > /dev/null 2>&1; then
		echo -e "${YELLOW}'zip' not found -- skipping .tpz packaging (install it, e.g. 'apt install zip' / 'brew install zip').${NC}" >&2
		return
	fi

	local staging="$OUT_DIR/.tpz_staging"
	rm -rf "$staging"
	mkdir -p "$staging/templates"

	local found=0
	local d f
	for d in "$OUT_DIR/templates"; do
		[[ -d "$d" ]] || continue
		for f in "$d"/*; do
			[[ -f "$f" ]] || continue
			cp "$f" "$staging/templates/"
			found=1
		done
	done

	if [[ "$found" -eq 0 ]]; then
		rm -rf "$staging"
		return
	fi

	echo "$VERSION" > "$staging/templates/version.txt"

	local tpz="$OUT_DIR/godot-webgpu-export-templates-$VERSION.tpz"
	rm -f "$tpz"
	(cd "$staging" && zip -rq "$tpz" templates)
	rm -rf "$staging"
	echo -e "${GREEN}Export template package -> $tpz${NC}"
}

build_editor() {
	echo -e "${BOLD}Building editor (platform=$HOST_PLATFORM)...${NC}"
	# webgpu=yes is required for the native editor's own export-time shader
	# baker to actually bake anything (WEBGPU_SHADER_BAKER_ENABLED, gated on
	# `env["webgpu"] and env.editor_build` -- see platform/*/detect.py).
	# Omitting it silently produces a working editor that exports fine but
	# never bakes any shader.
	scons platform="$HOST_PLATFORM" target=editor webgpu=yes -j"$JOBS"

	local dest="$OUT_DIR/editor"
	mkdir -p "$dest"
	local found=0
	for f in bin/godot."$HOST_PLATFORM".editor*; do
		[[ -f "$f" ]] || continue
		cp "$f" "$dest/"
		found=1
	done
	if [[ "$found" -eq 0 ]]; then
		echo -e "${RED}Editor build succeeded but no output binary was found in bin/.${NC}" >&2
		exit 1
	fi
	echo -e "${GREEN}Editor -> $dest${NC}"

	# The editor's shader baker (wgsl_bake_subprocess.cpp's
	# _find_wgsl_convert_cli()) looks for wgsl_convert_cli next to the
	# RUNNING editor executable's own path, not bin/ or $PATH -- built here
	# (host-native, safe) rather than in build_windows_editor()/
	# build_macos_editor() below, which cross-compile: wgsl_cli/build.sh
	# picks its platform-specific sources from `uname -s` (the HOST, always
	# Linux/macOS here, never the cross-compile target), so cross-compiling
	# it via mingw/osxcross would silently produce a broken, wrong-OS binary
	# rather than a working one -- not attempted.
	build_wgsl_cli
	cp bin/wgsl_convert_cli "$dest/"
	echo -e "${GREEN}wgsl_convert_cli -> $dest${NC}"
}

build_wgsl_cli() {
	echo -e "${BOLD}Building wgsl_convert_cli (native SPIR-V -> WGSL precompile tool)...${NC}"
	./drivers/webgpu/wgsl_cli/build.sh
	echo -e "${GREEN}wgsl_convert_cli -> bin/wgsl_convert_cli${NC}"
}

# Where the editor looks for this version's export templates when exporting.
case "$HOST_PLATFORM" in
	macos) EDITOR_TEMPLATES_DIR="$HOME/Library/Application Support/Godot/export_templates/$VERSION" ;;
	*) EDITOR_TEMPLATES_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/godot/export_templates/$VERSION" ;;
esac

# The WebGL 2 templates (web_webgl_*), which the Web export's "WebGL 2" and "WebGPU with WebGL 2 fallback" renderers
# use, are built after each WebGPU pair. `./build.sh --skip-webgl` (or SKIP_WEBGL=1) leaves them out.
SKIP_WEBGL="${SKIP_WEBGL:-0}"
RELEASE_LTO="${RELEASE_LTO:-yes}"
for arg in "$@"; do
	[[ "$arg" == "--skip-webgl" ]] && SKIP_WEBGL=1
	[[ "$arg" == "--no-lto" ]] && RELEASE_LTO=no
done
# Added to every template_release scons call below (not to debug templates or the editor).
RELEASE_LTO_ARGS=()
[[ "$RELEASE_LTO" == "yes" ]] && RELEASE_LTO_ARGS=(production=yes)
# macOS: platform/macos/detect.py leaves LTO off under production=yes ("benefits not clearly established"), so ask for it.
MACOS_LTO_ARGS=(${RELEASE_LTO_ARGS[@]+"${RELEASE_LTO_ARGS[@]}"})
[[ "$RELEASE_LTO" == "yes" ]] && MACOS_LTO_ARGS+=(lto=thin)

# Builds one threads=no web template, with or without GDExtension
# support (dlink), and installs it into $3 under the name Godot's export
# templates folder expects (export_plugin.h's _get_template_name(): "web" +
# ["_dlink"] + "_nothreads" + "_debug.zip"/"_release.zip"; "web_webgl" for the
# WebGL 2 templates, built with webgpu=no opengl3=yes and given a ".webgl" suffix by
# platform/web/detect.py). The scons output name is spelled out rather than taken
# as the newest bin/ zip, which would pick up whichever variant happened to be built last.
build_web_template() {
	local dlink="$1" target="$2" dest="$3" renderer="${4:-webgpu}"
	local label="debug"
	[[ "$target" == "template_release" ]] && label="release"
	local renderer_args=(webgpu=yes opengl3=no) dest_name="web"
	if [[ "$renderer" == "webgl" ]]; then
		renderer_args=(webgpu=no opengl3=yes)
		dest_name="web_webgl"
	fi
	echo -e "${BOLD}Building web/$renderer export template ($label, dlink=$dlink, threads=no)...${NC}"
	local lto_args=()
	[[ "$target" == "template_release" ]] && lto_args=(${RELEASE_LTO_ARGS[@]+"${RELEASE_LTO_ARGS[@]}"})
	scons platform=web target="$target" dlink_enabled="$dlink" "${renderer_args[@]}" ${lto_args[@]+"${lto_args[@]}"} threads=no -j"$JOBS"

	local scons_zip="bin/godot.web.$target.wasm32.nothreads"
	[[ "$dlink" == "yes" ]] && scons_zip+=".dlink"
	[[ "$renderer" == "webgl" ]] && scons_zip+=".webgl"
	scons_zip+=".zip"
	if [[ ! -f "$scons_zip" ]]; then
		echo -e "${RED}Web template build succeeded but $scons_zip wasn't found.${NC}" >&2
		exit 1
	fi
	[[ "$dlink" == "yes" ]] && dest_name+="_dlink"
	dest_name+="_nothreads_$label.zip"
	cp "$scons_zip" "$dest/$dest_name"
	echo -e "${GREEN}Web template -> $dest/$dest_name${NC}"
}

# Both WebGL 2 templates of a dlink setting, unless skipped.
build_webgl_pair() {
	local dlink="$1" dest="$2"
	[[ "$SKIP_WEBGL" -eq 1 ]] && return 0
	build_web_template "$dlink" template_debug "$dest" webgl
	build_web_template "$dlink" template_release "$dest" webgl
}

build_templates() {
	if [[ ! -f "$EMSDK_DIR/emsdk_env.sh" ]]; then
		echo -e "${RED}Emscripten not found at $EMSDK_DIR (set EMSDK_DIR to override).${NC}" >&2
		exit 1
	fi
	# shellcheck source=/dev/null
	source "$EMSDK_DIR/emsdk_env.sh" > /dev/null
	source misc/scripts/ccache_env.sh # emsdk_env.sh just put its own em++ ahead of ccache's.

	# wgsl_convert_cli MUST be built (and current) before this: SCons's
	# `webgpu=yes` build runs drivers/webgpu/wgsl_precompile.py, which shells
	# out to bin/wgsl_convert_cli to precompile every built-in engine
	# shader's WGSL ahead of time. Then force-delete the generated table
	# SCons produces from that: its own Depends() only names
	# wgsl_precompile.py itself, not wgsl_convert_cli's binary or any of the
	# C++/vendored-SPIRV-Cross sources that actually determine its output, so an
	# incremental build would otherwise silently keep serving whatever WGSL
	# a stale wgsl_convert_cli produced last time.
	build_wgsl_cli
	if [[ -f "drivers/webgpu/wgsl_precompiled.gen.h" ]]; then
		echo -e "${BOLD}Removing drivers/webgpu/wgsl_precompiled.gen.h to force a fresh precompile...${NC}"
		rm -f drivers/webgpu/wgsl_precompiled.gen.h
	fi


	# Half the web templates below are dlink_enabled=yes. This applies whatever
	# Emscripten patch this version still needs (none on 6.0.12), and `emsdk install`/an
	# emsdk update overwrites the toolchain tree -- so run it here, after the environment is set up, on
	# every run. Idempotent; refuses rather than fuzzily applying if upstream has
	# moved any of the text it pins. Only a threads=yes dlink build actually breaks
	# without them, and these builds are threads=no, so warn and keep going rather
	# than failing the whole run. See misc/emsdk_patches/README.md.
	echo -e "${BOLD}Applying Emscripten toolchain patches...${NC}"
	if ./misc/emsdk_patches/apply.sh --apply; then
		echo -e "${BOLD}Emscripten toolchain ready.${NC}"
	else
		echo -e "${YELLOW}Warning: could not patch the Emscripten toolchain. These threads=no${NC}" >&2
		echo -e "${YELLOW}templates are fine without it, but a threads=yes dlink build would not${NC}" >&2
		echo -e "${YELLOW}boot. See misc/emsdk_patches/README.md.${NC}" >&2
	fi

	local dest="$OUT_DIR/templates"
	mkdir -p "$dest"

	# The no-threads, no-dlink pair first (webgpu_notes/TASKS.md 2.50): it is
	# what most exports use, so it is installed as soon as it exists and the user
	# can export while the GDExtension (dlink) pair builds.
	build_web_template no template_debug "$dest"
	build_web_template no template_release "$dest"
	echo
	echo -e "${GREEN}${BOLD}==> Ready to export: web_nothreads_debug.zip + web_nothreads_release.zip installed in $dest${NC}"
	# pwd -P rather than readlink -f, which older macOS lacks.
	if [[ "$(cd "$dest" && pwd -P)" != "$(cd "$EDITOR_TEMPLATES_DIR" 2> /dev/null && pwd -P || echo "$EDITOR_TEMPLATES_DIR")" ]]; then
		echo -e "${YELLOW}    That is not the editor's export templates folder ($EDITOR_TEMPLATES_DIR):${NC}"
		echo -e "${YELLOW}    copy the two there, or symlink that folder to $dest, to export with them now.${NC}"
	fi
	echo -e "${GREEN}    The WebGL 2 pair and the GDExtension (dlink) pairs build next; exporting with these two is safe meanwhile.${NC}"

	build_webgl_pair no "$dest"
	build_web_template yes template_debug "$dest"
	build_web_template yes template_release "$dest"
	build_webgl_pair yes "$dest"
	package_tpz
}

check_mingw() {
	if ! command -v x86_64-w64-mingw32-gcc > /dev/null 2>&1; then
		echo -e "${RED}MinGW-w64 not found (expected x86_64-w64-mingw32-gcc on PATH).${NC}" >&2
		echo -e "${RED}Install it (e.g. 'apt install mingw-w64' or 'brew install mingw-w64') to cross-build for Windows.${NC}" >&2
		exit 1
	fi
	# Thin archives break at link time when cross-compiling from Linux with
	# this mingw-w64/binutils combo ("error opening thin archive member") —
	# see the GODOT_MINGW_NO_THIN_AR guard in platform/windows/detect.py.
	export GODOT_MINGW_NO_THIN_AR=1
}

check_osxcross() {
	if [[ "$HOST_PLATFORM" == "macos" ]]; then
		return
	fi
	if [[ -z "${OSXCROSS_ROOT:-}" ]] && [[ -d "$HOME/osxcross/target/bin" ]]; then
		export OSXCROSS_ROOT="$HOME/osxcross"
	fi
	if [[ -n "${OSXCROSS_ROOT:-}" ]]; then
		export PATH="$OSXCROSS_ROOT/target/bin:$PATH"
	fi
	local clang_bin
	clang_bin="$(compgen -G "${OSXCROSS_ROOT:-/nonexistent}/target/bin/x86_64-apple-darwin*-clang" | head -1 || true)"
	if [[ -z "$clang_bin" ]]; then
		echo -e "${RED}osxcross not found (expected OSXCROSS_ROOT set, with a built x86_64-apple-darwin*-clang in its target/bin/).${NC}" >&2
		echo -e "${RED}See https://docs.godotengine.org/en/stable/contributing/development/compiling/compiling_for_macos.html for cross-compiling setup, or run this on a Mac.${NC}" >&2
		exit 1
	fi

	# platform/macos/detect.py builds the cross-compiler name from an
	# "osxcross_sdk" scons var (default: the stale placeholder "darwin16"),
	# not from whatever osxcross actually built — so it must be passed
	# explicitly to match, e.g. "darwin24.5" for x86_64-apple-darwin24.5-clang.
	OSXCROSS_SDK_VER="$(basename "$clang_bin" | sed -E 's/^x86_64-apple-(darwin[0-9.]+)-clang$/\1/')"

	# The osxcross wrapper binaries (e.g. arm64-apple-darwinNN-clang++) exec
	# the literal unversioned "clang"/"clang++" via PATH at runtime — not
	# whatever CC/CXX osxcross itself was built with. Ubuntu's default
	# "clang" alias is often too old for recent SDK headers (e.g. the
	# `visionOS` availability platform needs clang 19+), so shim "clang"/
	# "clang++" to a known-good pinned version, ahead of PATH.
	#
	# Pinned (not "whatever's newest installed") because this version also
	# needs compiler-rt built+installed into ITS OWN resource dir (the
	# wrapper's implicit link step needs it for @available's runtime
	# check, e.g. ___isPlatformVersionAtLeast) — see README.COMPILER-RT.md.
	# Override by exporting OSXCROSS_CLANG_VER before running this script.
	local pinned_clang="${OSXCROSS_CLANG_VER:-19}"
	if ! command -v "clang-$pinned_clang" > /dev/null 2>&1; then
		echo -e "${RED}clang-$pinned_clang not found (needed as the osxcross host compiler; install it or set OSXCROSS_CLANG_VER).${NC}" >&2
		exit 1
	fi
	local shim_dir="/tmp/osxcross-clang-shim"
	mkdir -p "$shim_dir"
	ln -sf "$(command -v "clang-$pinned_clang")" "$shim_dir/clang"
	ln -sf "$(command -v "clang++-$pinned_clang")" "$shim_dir/clang++"
	export PATH="$shim_dir:$PATH"

	local resource_dir
	resource_dir="$(clang-"$pinned_clang" -print-resource-dir)"
	if [[ ! -f "$resource_dir/lib/darwin/libclang_rt.osx.a" ]]; then
		echo -e "${RED}compiler-rt isn't installed for clang-$pinned_clang ($resource_dir/lib/darwin/ is missing libclang_rt.osx.a).${NC}" >&2
		echo -e "${RED}Build it: cd \$OSXCROSS_ROOT && PATH=\"\$OSXCROSS_ROOT/target/bin:\$PATH\" ./build_compiler_rt.sh${NC}" >&2
		echo -e "${RED}then copy build/compiler-rt/compiler-rt/build/lib/darwin/* and include/sanitizer into $resource_dir/lib/darwin/ and $resource_dir/include/ (needs sudo).${NC}" >&2
		exit 1
	fi
}

build_windows_editor() {
	check_mingw
	echo -e "${BOLD}Building editor (platform=windows)...${NC}"
	# webgpu=yes needed for the shader baker to actually bake -- see build_editor()'s comment.
	scons platform=windows target=editor arch=x86_64 use_mingw=yes d3d12=no webgpu=yes -j"$JOBS"

	local dest="$OUT_DIR/editor_windows"
	mkdir -p "$dest"
	local found=0
	for f in bin/godot.windows.editor.x86_64*.exe; do
		[[ -f "$f" ]] || continue
		cp "$f" "$dest/"
		found=1
	done
	if [[ "$found" -eq 0 ]]; then
		echo -e "${RED}Windows editor build succeeded but no .exe was found in bin/.${NC}" >&2
		exit 1
	fi
	echo -e "${GREEN}Windows editor -> $dest${NC}"

	# wgsl_convert_cli.exe is deliberately NOT built/copied here -- see
	# build_editor()'s comment on why cross-compiling it via mingw would
	# silently produce a broken, wrong-OS binary. Shader baking will no-op
	# gracefully (unbaked shaders still work via the runtime conversion)
	# for editors built by this function until that's fixed properly (needs
	# wgsl_cli/build.sh to pick its compiler and target from the target, not
	# `uname -s`) or built natively on Windows instead.
}

build_windows_templates() {
	check_mingw

	echo -e "${BOLD}Building Windows export template (debug)...${NC}"
	scons platform=windows target=template_debug arch=x86_64 use_mingw=yes d3d12=no -j"$JOBS"

	echo -e "${BOLD}Building Windows export template (release)...${NC}"
	scons platform=windows target=template_release arch=x86_64 use_mingw=yes d3d12=no ${RELEASE_LTO_ARGS[@]+"${RELEASE_LTO_ARGS[@]}"} -j"$JOBS"

	local dest="$OUT_DIR/templates"
	mkdir -p "$dest"

	local dbg="bin/godot.windows.template_debug.x86_64.exe"
	local dbg_console="bin/godot.windows.template_debug.x86_64.console.exe"
	local rel="bin/godot.windows.template_release.x86_64.exe"
	local rel_console="bin/godot.windows.template_release.x86_64.console.exe"
	if [[ ! -f "$dbg" || ! -f "$rel" ]]; then
		echo -e "${RED}Windows template build succeeded but an .exe wasn't found in bin/.${NC}" >&2
		exit 1
	fi

	cp "$dbg" "$dest/windows_debug_x86_64.exe"
	cp "$rel" "$dest/windows_release_x86_64.exe"
	[[ -f "$dbg_console" ]] && cp "$dbg_console" "$dest/windows_debug_x86_64_console.exe"
	[[ -f "$rel_console" ]] && cp "$rel_console" "$dest/windows_release_x86_64_console.exe"
	echo -e "${GREEN}Windows templates -> $dest${NC}"
	package_tpz
}

build_macos_editor() {
	check_osxcross

	# arm64-only: Vulkan/MoltenVK needs a macOS-only .app installer we can't
	# run from Linux, and Metal (the no-extra-deps option) only supports
	# arm64 (x86_64 falls back to a non-functional renderer without it).
	# vulkan=no here avoids the MoltenVK SDK requirement entirely.
	echo -e "${BOLD}Building editor (platform=macos, arm64)...${NC}"
	# webgpu=yes needed for the shader baker to actually bake -- see build_editor()'s comment.
	scons platform=macos target=editor arch=arm64 vulkan=no osxcross_sdk="$OSXCROSS_SDK_VER" bundle_sign_identity="" generate_bundle=yes webgpu=yes -j"$JOBS"

	local dest="$OUT_DIR/editor_macos"
	mkdir -p "$dest"
	local app
	app="$(ls -td bin/*.app 2> /dev/null | head -1 || true)"
	if [[ -z "$app" ]]; then
		echo -e "${RED}macOS editor build succeeded but no .app bundle was found in bin/.${NC}" >&2
		exit 1
	fi
	rm -rf "$dest/$(basename "$app")"
	cp -R "$app" "$dest/"
	echo -e "${GREEN}macOS editor -> $dest/$(basename "$app")${NC}"

	# wgsl_convert_cli is deliberately NOT built/copied here -- see
	# build_editor()'s comment on why cross-compiling it via osxcross would
	# silently produce a broken, wrong-OS binary (wgsl_cli/build.sh picks
	# its compiler and target from `uname -s`, i.e. Linux, not the macOS target).
	# Shader baking will no-op gracefully (unbaked shaders still work via the
	# runtime conversion) for editors built by this function until that's
	# fixed properly, or built natively via build-macos.sh instead (which
	# does build and place a real wgsl_convert_cli, since it runs on an
	# actual Mac).
}

build_macos_templates() {
	check_osxcross

	# arm64-only, same reasoning as build_macos_editor (vulkan=no, no x86_64).
	# generate_bundle's template packaging needs both template_debug and
	# template_release already built before it can zip them together, so
	# these must stay as two separate scons calls.
	echo -e "${BOLD}Building macOS export template (debug, arm64)...${NC}"
	scons platform=macos target=template_debug arch=arm64 vulkan=no osxcross_sdk="$OSXCROSS_SDK_VER" -j"$JOBS"

	echo -e "${BOLD}Building macOS export template (release, arm64) + bundling...${NC}"
	scons platform=macos target=template_release arch=arm64 vulkan=no osxcross_sdk="$OSXCROSS_SDK_VER" bundle_sign_identity="" generate_bundle=yes ${MACOS_LTO_ARGS[@]+"${MACOS_LTO_ARGS[@]}"} -j"$JOBS"

	local dest="$OUT_DIR/templates"
	mkdir -p "$dest"

	local zip
	zip="$(ls -t bin/godot_macos*.zip 2> /dev/null | head -1 || true)"
	if [[ -z "$zip" ]]; then
		echo -e "${RED}macOS template build succeeded but a .zip wasn't found in bin/.${NC}" >&2
		exit 1
	fi

	cp "$zip" "$dest/macos.zip"
	echo -e "${GREEN}macOS templates -> $dest${NC}"
	package_tpz
}

build_all() {
	build_editor
	build_templates
	build_windows_editor
	build_windows_templates
	build_macos_editor
	build_macos_templates
}

clean_cache() {
	local size
	size="$(du -sh bin/obj .sconsign*.dblite 2> /dev/null | awk '{sum=sum" "$1} END{print sum}')"
	echo -e "${YELLOW}This deletes bin/obj/ and .sconsign*.dblite (intermediate objects + scons' dependency cache),${NC}"
	echo -e "${YELLOW}forcing a full rebuild from scratch next time. Current size:${size:- (nothing to clean)}${NC}"
	read -rp "Are you sure? [y/N]: " confirm
	if [[ "$confirm" != "y" && "$confirm" != "Y" ]]; then
		echo "Cancelled."
		return
	fi
	rm -rf bin/obj
	rm -f .sconsign*.dblite
	echo -e "${GREEN}Build cache cleared.${NC}"
}

show_menu() {
	echo
	echo -e "${BOLD}Godot WebGPU Build${NC}"
	echo "  Version: $VERSION"
	echo "  Output:  builds/$VERSION/"
	echo
	echo "  1) Editor only ($HOST_PLATFORM)"
	echo "  2) Templates only (web, threads=no: debug + release, without then with GDExtension, WebGPU then WebGL 2 -- also rebuilds wgsl_convert_cli first)"
	echo "  3) Editor + templates ($HOST_PLATFORM + web)"
	echo "  4) Windows: editor only"
	echo "  5) Windows: templates only (debug + release)"
	echo "  6) Windows: editor + templates"
	echo "  7) macOS: editor only (arm64)"
	echo "  8) macOS: templates only (arm64)"
	echo "  9) macOS: editor + templates"
	echo " 10) Build ALL targets (editor + templates, all platforms)"
	echo " 11) wgsl_convert_cli only (native SPIR-V -> WGSL precompile tool)"
	echo " 12) Clear build cache (bin/obj/ + .sconsign*.dblite)"
	echo " 13) Quit"
	echo
}

main() {
	show_menu
	read -rp "Select an option [1-13]: " choice
	case "$choice" in
		1) build_editor ;;
		2) build_templates ;;
		3)
			build_editor
			build_templates
			;;
		4) build_windows_editor ;;
		5) build_windows_templates ;;
		6)
			build_windows_editor
			build_windows_templates
			;;
		7) build_macos_editor ;;
		8) build_macos_templates ;;
		9)
			build_macos_editor
			build_macos_templates
			;;
		10) build_all ;;
		11) build_wgsl_cli ;;
		12)
			clean_cache
			exit 0
			;;
		13)
			echo "Bye."
			exit 0
			;;
		*)
			echo -e "${YELLOW}Invalid choice.${NC}"
			exit 1
			;;
	esac
	echo
	echo -e "${GREEN}Done. Output in builds/$VERSION/${NC}"
}

main "$@"
