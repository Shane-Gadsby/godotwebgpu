# shellcheck shell=bash
# Puts ccache in front of the compilers. Source it, do not run it:
#
#   source misc/scripts/ccache_env.sh
#
# Source it again after emsdk_env.sh, which puts its own em++ first on PATH. Every build script here does this, and a
# scons run by hand should too: SCons signs each object with the resolved compiler path, so switching between builds with
# and without ccache recompiles everything. Does nothing when ccache is not installed. USE_CCACHE=no bypasses the cache
# but keeps the compiler path, so it costs no recompile.
#
# One cache per project, all under /mnt/109313D2109313D2/ccaches/<project> (task 552): the "ccache" this puts on PATH is
# the per-project wrapper (misc/scripts/ccache_per_project/, installed by its switch.sh), which names the project after
# the git common directory, so every worktree of a repository shares one cache, and each cache folder has its own
# ccache.conf (size, compression, base_dir). Without the installed wrapper, or without the cache root, this falls back to
# the plain /usr/bin/ccache and the cache named by ~/.config/ccache/ccache.conf. GODOT_CCACHE_BIN picks another ccache.
#
# Where the cache lives, its size and its options come from ccache's own config (`ccache -p`), never from CCACHE_DIR:
# SCons hands native compilers only PATH (plus what import_env_vars names), so an exported CCACHE_DIR splits the cache in
# two, and ccache then also skips the user's config file (base_dir, max_size).

GODOT_CCACHE_WRAPPER="${GODOT_CCACHE_WRAPPER:-/mnt/109313D2109313D2/applications/ccache-per-project/ccache}"
GODOT_CCACHE_ROOT="${CCACHE_PROJECTS_ROOT:-/mnt/109313D2109313D2/ccaches}"

_godot_ccache_setup() {
	local ccache_bin name dir per_project=0
	if [[ -n "${GODOT_CCACHE_BIN:-}" ]]; then
		ccache_bin="$GODOT_CCACHE_BIN"
		per_project=1
	elif [[ -x "$GODOT_CCACHE_WRAPPER" && -d "$GODOT_CCACHE_ROOT" ]]; then
		ccache_bin="$GODOT_CCACHE_WRAPPER"
		per_project=1
	else
		ccache_bin="$(command -v ccache)" || return 0
	fi
	dir="${XDG_CACHE_HOME:-$HOME/.cache}/godotwebgpu-ccache-bin"
	mkdir -p "$dir" || return 0

	# MinGW's, when installed (build.sh's Windows cross-builds).
	for name in x86_64-w64-mingw32-gcc x86_64-w64-mingw32-g++ x86_64-w64-mingw32-gcc-posix x86_64-w64-mingw32-g++-posix; do
		if command -v "$name" > /dev/null 2>&1; then
			[[ "$(readlink "$dir/$name" 2> /dev/null)" == "$ccache_bin" ]] || ln -sf "$ccache_bin" "$dir/$name" || return 0
		fi
	done

	# emcc is not shadowed: platform/web/detect.py finds the Emscripten root through it. Its C files are cached by the
	# wrapper below instead.
	# "ccache" itself too: the Emscripten wrapper below calls it by name, and /usr/bin/ccache would use the plain config.
	for name in ccache cc c++ gcc g++ clang clang++ em++; do
		[[ "$(readlink "$dir/$name" 2> /dev/null)" == "$ccache_bin" ]] || ln -sf "$ccache_bin" "$dir/$name" || return 0
	done

	# Emscripten runs this in front of its clang. Only C goes through ccache here: em++ is cached as a whole already, and
	# caching its inner clang as well would store every C++ object twice.
	local wrapper="$dir/em-clang-wrapper"
	if [[ ! -x "$wrapper" ]]; then
		cat > "$wrapper.$$" <<- 'EOF'
			#!/bin/sh
			case " $* " in
			*".c "*) exec ccache "$@" ;;
			esac
			exec "$@"
		EOF
		chmod +x "$wrapper.$$" && mv -f "$wrapper.$$" "$wrapper"
	fi
	export EM_COMPILER_WRAPPER="$wrapper"

	case "$PATH" in
		"$dir":*) ;;
		*) export PATH="$dir:$PATH" ;;
	esac

	# ccache's default of 5 GB does not hold one full run of build-linux.sh. A per-project cache has its own max_size in
	# its ccache.conf (and an environment value would override it).
	if [[ "$per_project" -eq 0 && -z "${CCACHE_MAXSIZE:-}" ]] && ccache -p 2> /dev/null | grep -q '^(default) max_size'; then
		export CCACHE_MAXSIZE=30G
	fi
	if [[ "${USE_CCACHE:-yes}" == "no" ]]; then
		export CCACHE_DISABLE=1
	fi
	GODOT_CCACHE_ACTIVE=1
}

GODOT_CCACHE_ACTIVE=0
_godot_ccache_setup
# For native scons runs, which would not see these otherwise. Names that are unset are skipped.
export GODOT_CCACHE_SCONS_ARG="import_env_vars=CCACHE_DISABLE,CCACHE_MAXSIZE"
