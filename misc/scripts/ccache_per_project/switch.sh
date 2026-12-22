#!/usr/bin/env bash
# Moves this PC's ccache to one folder per project under /mnt/109313D2109313D2/ccaches (task 552), or back. The user chose the
# fast drive over the spinning one (a warm rebuild was 3 to 4.5 times slower there); the build queue's daily chore keeps it bounded.
#
#   switch.sh status   what is installed, and each cache's size and hit rate
#   switch.sh sync     copies the old SSD cache into <root>/godotwebgpu (additive; run it again just before "on")
#   switch.sh on [--hot-tier <dir>] [--ignore-builds]
#                      builds and installs the wrapper, syncs, points the build symlinks and PATH at it. With --hot-tier
#                      each project's working cache is <dir>/<project> (a fast drive) and <root>/<project> is its ccache
#                      secondary storage: stores go to both, a primary miss found there is copied up, the primary may be
#                      small. The old SSD cache is copied into <dir>/godotwebgpu instead of <root>.
#   switch.sh trim [days]   two-tier only: deletes secondary entries not hit for N days (default 90); ccache never
#                      cleans a secondary itself. Hits touch entries (update-mtime), so this drops what is really unused.
#   switch.sh off      undoes "on"; the cache folders and the old SSD cache are left where they are
#
# Do it when no build is running (`on` checks): a build that started before the switch and one that starts after it would
# use different caches. The first build of an existing tree after "on" recompiles every object once (SCons records the
# compiler's file, and the wrapper is another file than /usr/bin/ccache), all of it ccache hits; new trees are not affected.
#
# What "on" changes, and "off" puts back:
#   1. <apps>/ccache-per-project/ccache (the wrapper) and bin/ccache, a link to it. <apps> is /mnt/109313D2109313D2/applications.
#   2. ~/.cache/godotwebgpu-ccache-bin/*: the compiler links point at the wrapper instead of /usr/bin/ccache.
#   3. PATH: ~/.config/environment.d/60-ccache-per-project.conf (next login) and a marked block in ~/.bashrc, so any build on this
#      PC that runs `ccache` reaches the wrapper.
# It never edits ~/.config/ccache/ccache.conf, so the plain ccache (and the old cache) still work for anything that bypasses PATH.

set -euo pipefail

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPS="${CCACHE_APPS_DIR:-/mnt/109313D2109313D2/applications/ccache-per-project}"
ROOT="${CCACHE_PROJECTS_ROOT:-/mnt/109313D2109313D2/ccaches}"
OLD_CACHE="${OLD_CCACHE_DIR:-/mnt/109313D2109313D2/temp/ccache}"
LINK_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/godotwebgpu-ccache-bin"
ENV_D="${XDG_CONFIG_HOME:-$HOME/.config}/environment.d/60-ccache-per-project.conf"
BASHRC="${BASHRC_FILE:-$HOME/.bashrc}"
MARK_BEGIN="# >>> ccache-per-project (task 552) >>>"
MARK_END="# <<< ccache-per-project <<<"

say() { echo "switch.sh: $*"; }

cmd_sync() {
	[[ -d "$ROOT" ]] || mkdir -p "$ROOT"
	mkdir -p "$ROOT/godotwebgpu"
	[[ -f "$ROOT/_defaults.conf" ]] || printf 'compression = true\ncompression_level = 9\nmax_size = 10G\nhash_dir = false\n' > "$ROOT/_defaults.conf"
	if [[ ! -f "$ROOT/godotwebgpu/ccache.conf" ]]; then
		cat > "$ROOT/godotwebgpu/ccache.conf" <<- 'CONF'
			# Cache for godotwebgpu and all its worktrees. Chosen by the ccache wrapper from the git common directory.
			compression = true
			# 19% smaller than the default level 1 for ~50 ms of CPU per compiled file; hits are no slower.
			compression_level = 9
			max_size = 100G
			# Paths under here are hashed relative to the build's folder, so the same file in another worktree is a hit.
			base_dir = /mnt/109313D2109313D2/godot-editors
			hash_dir = false
		CONF
	fi
	if [[ ! -d "$OLD_CACHE" ]]; then
		say "no old cache at $OLD_CACHE, nothing to copy" # Deleted on 2026-12-22, once every build used the new one.
		return 0
	fi
	if [[ -n "$HOT" ]]; then
		mkdir -p "$HOT/godotwebgpu"
		[[ -f "$HOT/godotwebgpu/ccache.conf" ]] || sed 's/^max_size = .*/max_size = 60G/' "$ROOT/godotwebgpu/ccache.conf" > "$HOT/godotwebgpu/ccache.conf"
		say "copying $OLD_CACHE to $HOT/godotwebgpu (additive)"
		nice rsync -a --exclude=ccache.conf --exclude=tmp/ --exclude=lock "$OLD_CACHE/" "$HOT/godotwebgpu/"
	else
		say "copying $OLD_CACHE to $ROOT/godotwebgpu (additive)"
		ionice -c3 nice rsync -a --exclude=ccache.conf --exclude=tmp/ --exclude=lock "$OLD_CACHE/" "$ROOT/godotwebgpu/"
	fi
}

HOT=""
[[ -f "$APPS/hot-tier" ]] && HOT="$(cat "$APPS/hot-tier")"

builds_running() { pgrep -ax scons > /dev/null 2>&1 || pgrep -x cc1plus > /dev/null 2>&1; }

cmd_on() {
	local ignore=0 hot=""
	while (($#)); do
		case "$1" in
			--ignore-builds) ignore=1; shift ;;
			--hot-tier) hot="$2"; shift 2 ;;
			*) say "unknown option $1"; exit 2 ;;
		esac
	done
	if builds_running && ((!ignore)); then
		pgrep -ax scons | cut -c1-120 >&2 || true
		say "a build is running; wait for it, or pass --ignore-builds"; exit 1
	fi
	mkdir -p "$APPS/bin"
	local defs=(-DDEFAULT_ROOT="\"$ROOT\"")
	if [[ -n "$hot" ]]; then
		mkdir -p "$hot"
		defs+=(-DDEFAULT_HOT_ROOT="\"$hot\"")
		printf '%s\n' "$hot" > "$APPS/hot-tier"
		HOT="$hot"
		# A flat copy made by an HDD-only sync shares names with nothing in the secondary's layout, but is dead weight there.
		if [[ -d "$ROOT/godotwebgpu/0" ]]; then
			say "leaving the flat copy in $ROOT/godotwebgpu; delete its 0..f folders when the tier is settled"
		fi
	else
		rm -f "$APPS/hot-tier"
		HOT=""
	fi
	gcc -O2 -static "${defs[@]}" -o "$APPS/ccache.new" "$SRC_DIR/ccache_project.c"
	mv -f "$APPS/ccache.new" "$APPS/ccache"
	ln -sfn ../ccache "$APPS/bin/ccache"
	cp -f "$SRC_DIR/ccache_project.c" "$APPS/ccache_project.c"
	cmd_sync
	# 2. The masquerade folder: retarget whatever points at a ccache.
	if [[ -d "$LINK_DIR" ]]; then
		local l
		for l in "$LINK_DIR"/*; do
			if [[ -L "$l" ]]; then ln -sfn "$APPS/ccache" "$l"; fi
		done
	fi
	# 3. PATH for everything else.
	mkdir -p "$(dirname "$ENV_D")"
	printf 'PATH=%s/bin:${PATH}\n' "$APPS" > "$ENV_D"
	if [[ -f "$BASHRC" ]] && ! grep -qF "$MARK_BEGIN" "$BASHRC"; then
		printf '\n%s\ncase ":$PATH:" in *":%s/bin:"*) ;; *) export PATH="%s/bin:$PATH" ;; esac\n%s\n' "$MARK_BEGIN" "$APPS" "$APPS" "$MARK_END" >> "$BASHRC"
	fi
	say "on. New shells and the next login see the wrapper first on PATH; build scripts that source ccache_env.sh use it now."
}

cmd_off() {
	if builds_running && [[ "${1:-}" != "--ignore-builds" ]]; then
		say "a build is running; wait for it, or pass --ignore-builds"; exit 1
	fi
	local l
	if [[ -d "$LINK_DIR" ]]; then
		for l in "$LINK_DIR"/*; do
			if [[ -L "$l" ]]; then ln -sfn /usr/bin/ccache "$l"; fi
		done
	fi
	rm -f "$ENV_D"
	if [[ -f "$BASHRC" ]] && grep -qF "$MARK_BEGIN" "$BASHRC"; then
		sed -i "\|$MARK_BEGIN|,\|$MARK_END|d" "$BASHRC"
	fi
	rm -f "$APPS/hot-tier" "$APPS/ccache" "$APPS/bin/ccache" # ccache_env.sh falls back to /usr/bin/ccache without the wrapper
	say "off. Caches under $ROOT and $OLD_CACHE are untouched."
}

cmd_status() {
	say "wrapper: $([[ -x "$APPS/ccache" ]] && echo "$APPS/ccache" || echo "not installed")"
	say "gcc link: $(readlink "$LINK_DIR/gcc" 2> /dev/null || echo none)"
	say "environment.d: $([[ -f "$ENV_D" ]] && echo present || echo absent); bashrc block: $(grep -qF "$MARK_BEGIN" "$BASHRC" 2> /dev/null && echo present || echo absent)"
	local d
	for d in "$ROOT"/*/; do
		[[ -f "$d/ccache.conf" ]] || continue
		printf '%s: ' "$(basename "$d")"
		CCACHE_DIR="${d%/}" ccache -s 2> /dev/null | grep -E 'Cache size|Hits:' | tr -s ' ' | tr '\n' ' '
		echo
	done
}

cmd_trim() {
	[[ -n "$HOT" ]] || { say "not a two-tier setup: ccache cleans each cache itself"; exit 1; }
	local days="${1:-90}" d
	for d in "$ROOT"/*/; do
		[[ -f "$d/ccache.conf" || -d "$HOT/$(basename "$d")" ]] || continue
		say "$(basename "$d"): deleting entries not hit for $days days"
		find "$d" -type f -mtime "+$days" -delete
	done
}

case "${1:-status}" in
	trim) shift; cmd_trim "$@" ;;
	status) cmd_status ;;
	sync) cmd_sync ;;
	on) shift; cmd_on "$@" ;;
	off) shift; cmd_off "$@" ;;
	*) sed -n '2,/^set -e/p' "$0" | sed '$d;s/^# \{0,1\}//'; exit 2 ;;
esac
