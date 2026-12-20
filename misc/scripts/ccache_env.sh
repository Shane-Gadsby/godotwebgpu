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
# Where the cache lives, its size and its options come from ccache's own config (`ccache -p`), never from CCACHE_DIR:
# SCons hands native compilers only PATH, so an exported CCACHE_DIR splits the cache in two, and ccache then also skips
# the user's config file (base_dir, max_size).

_godot_ccache_setup() {
	local ccache_bin name dir
	ccache_bin="$(command -v ccache)" || return 0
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
	for name in cc c++ gcc g++ clang clang++ em++; do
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

	# ccache's default of 5 GB does not hold one full run of build-linux.sh.
	if [[ -z "${CCACHE_MAXSIZE:-}" ]] && ccache -p 2> /dev/null | grep -q '^(default) max_size'; then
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
