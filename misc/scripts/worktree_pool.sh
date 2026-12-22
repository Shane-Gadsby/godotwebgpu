#!/usr/bin/env bash
# A standing pool of worktrees (wt-1 .. wt-6) and shared baseline builds. Task 552, process doc "Builds".
#
#   worktree_pool.sh take <task> [--base <branch>] [--seed <built tree>] [--slot <n>]
#       Locks a free slot, creates it on first use, switches it to branch w<task> (a new one from the base, or the one that
#       exists) and prints its path. The slot's build output (objects, .sconsign, bin/) stays where it was, so SCons sees only
#       what the branch changed. --seed copies the ignored build files of an already built tree into a slot that has none
#       yet, so even its first build is a small one.
#   worktree_pool.sh give [<slot or path>]
#       Frees the slot (the current folder's, with no argument). Refuses while the tree has uncommitted work. Detaches HEAD
#       where it stands, so the branch can be merged or deleted; no file changes, so the build output stays valid.
#   worktree_pool.sh list
#       Slots, who holds them, HEAD, and whether the tree is dirty.
#   worktree_pool.sh baseline publish [--tree <path>] [--include-dev]
#       Copies the editor, wgsl_convert_cli and the templates in <tree>/bin (default: this repo's main tree) into
#       artefacts/<commit>/ and keeps the newest five. <commit> is the one the editor was built from; files older than it are
#       left out. Refuses a tree with uncommitted changes to tracked files.
#   worktree_pool.sh baseline path [<commit>]     prints the newest baseline's folder (or the one for that commit)
#   worktree_pool.sh baseline list | prune
#
# Environment: WT_ROOT (where the slots live, default the folder that holds the main tree), WT_PREFIX (default wt-),
# WT_COUNT (6), WT_BASE (webgpu-4.8), WT_POOL_DIR (locks, default $WT_ROOT/.wt-pool),
# ARTEFACTS_DIR (/mnt/109313D2109313D2/temp/artefacts), ARTEFACTS_KEEP (5).
# Never builds, merges or pushes. Never deletes a branch or a build.

set -euo pipefail

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GIT_COMMON="$(git -C "$SELF_DIR" rev-parse --path-format=absolute --git-common-dir)"
MAIN_TREE="$(dirname "$GIT_COMMON")"
WT_ROOT="${WT_ROOT:-$(dirname "$MAIN_TREE")}"
WT_PREFIX="${WT_PREFIX:-wt-}"
WT_COUNT="${WT_COUNT:-6}"
WT_BASE="${WT_BASE:-webgpu-4.8}"
WT_POOL_DIR="${WT_POOL_DIR:-$WT_ROOT/.wt-pool}"
ARTEFACTS_DIR="${ARTEFACTS_DIR:-/mnt/109313D2109313D2/temp/artefacts}"
ARTEFACTS_KEEP="${ARTEFACTS_KEEP:-5}"

# Baseline folders, newest first.
baselines() { find "$ARTEFACTS_DIR" -mindepth 1 -maxdepth 1 -type d -printf '%T@ %p\n' 2> /dev/null | sort -rn | cut -d' ' -f2-; }

die() { echo "worktree_pool: $*" >&2; exit 1; }

slot_path() { echo "$WT_ROOT/$WT_PREFIX$1"; }
lock_dir() { echo "$WT_POOL_DIR/$WT_PREFIX$1.taken"; }

# Slot number for an argument that is a number, a slot name or a path inside a slot.
slot_of() {
	local a="${1:-$PWD}" n
	if [[ "$a" =~ ^[0-9]+$ ]]; then echo "$a"; return; fi
	a="$(cd "$a" 2> /dev/null && pwd -P || echo "$a")"
	for n in $(seq 1 "$WT_COUNT"); do
		local p
		p="$(slot_path "$n")"
		p="$(cd "$p" 2> /dev/null && pwd -P || echo "$p")"
		if [[ "$a" == "$p" || "$a" == "$p"/* || "$a" == "$(basename "$p")" ]]; then echo "$n"; return; fi
	done
	die "$1 is not one of the pool's slots"
}

dirty() { # tracked changes or untracked files that are not ignored
	[[ -n "$(git -C "$1" status --porcelain --untracked-files=normal 2> /dev/null | head -1)" ]]
}

cmd_take() {
	local task="" base="$WT_BASE" seed="" only=""
	while (($#)); do
		case "$1" in
			--base) base="$2"; shift 2 ;;
			--seed) seed="$2"; shift 2 ;;
			--slot) only="$2"; shift 2 ;;
			-*) die "unknown option $1" ;;
			*) task="$1"; shift ;;
		esac
	done
	[[ -n "$task" ]] || die "usage: take <task> [--base <branch>] [--seed <tree>] [--slot <n>]"
	local branch="w$task"
	git -C "$MAIN_TREE" rev-parse --verify --quiet "$base^{commit}" > /dev/null || die "base $base does not exist"
	mkdir -p "$WT_POOL_DIR"
	local n slots
	slots="${only:-$(seq 1 "$WT_COUNT")}"
	# A task that already holds a slot keeps it.
	for n in $slots; do
		if [[ -f "$(lock_dir "$n")/info" ]] && grep -qx "task=$task" "$(lock_dir "$n")/info"; then
			slot_path "$n"
			return
		fi
	done
	for n in $slots; do
		local lock p
		lock="$(lock_dir "$n")"
		p="$(slot_path "$n")"
		mkdir "$lock" 2> /dev/null || continue
		if [[ ! -e "$p/.git" ]]; then
			if ! git -C "$MAIN_TREE" worktree add --detach "$p" "$base" > /dev/null 2>&1; then
				rmdir "$lock"; die "could not create $p"
			fi
			if [[ -n "$seed" ]]; then seed_from "$seed" "$p"; fi
		elif dirty "$p"; then
			echo "worktree_pool: $p has uncommitted work, skipping it" >&2
			rmdir "$lock"; continue
		fi
		local err
		if git -C "$MAIN_TREE" rev-parse --verify --quiet "refs/heads/$branch" > /dev/null; then
			err="$(git -C "$p" checkout "$branch" 2>&1)" || { rmdir "$lock"; die "checkout of $branch failed in $p: $err"; }
		else
			err="$(git -C "$p" checkout -b "$branch" "$base" 2>&1)" || { rmdir "$lock"; die "checkout -b $branch failed in $p: $err"; }
		fi
		printf 'task=%s\nbranch=%s\nbase=%s\ntaken=%s\nuser=%s\n' "$task" "$branch" "$base" "$(date -Is)" "${USER:-?}" > "$lock/info"
		echo "$p"
		return
	done
	die "no free slot (run: worktree_pool.sh list)"
}

# Copies the ignored files (objects, generated sources, .sconsign, bin/) of a built tree into a fresh slot.
seed_from() {
	local src="$1" dst="$2"
	[[ -d "$src/.git" || -f "$src/.git" ]] || die "--seed $src is not a git tree"
	echo "worktree_pool: seeding $dst from $src (ignored build files only)" >&2
	git -C "$src" ls-files --others --ignored --exclude-standard -z --directory \
		| grep -zv -e '^\.git/' -e '^webgpu_tests/.*node_modules' > "$WT_POOL_DIR/.seed.$$"
	rsync -a --recursive --from0 --files-from="$WT_POOL_DIR/.seed.$$" "$src/" "$dst/"
	rm -f "$WT_POOL_DIR/.seed.$$"
}

cmd_give() {
	local n p lock
	n="$(slot_of "${1:-$PWD}")"
	p="$(slot_path "$n")"
	lock="$(lock_dir "$n")"
	[[ -d "$lock" ]] || die "slot $n is not taken"
	if dirty "$p"; then
		git -C "$p" status --short | head -10 >&2
		die "$p has uncommitted work: commit or discard it first"
	fi
	git -C "$p" checkout --detach --quiet
	rm -f "$lock/info"
	rmdir "$lock"
	echo "slot $n free (HEAD $(git -C "$p" rev-parse --short HEAD), branch kept)"
}

cmd_list() {
	local n p lock
	printf '%-6s %-10s %-22s %-10s %s\n' slot state "task / branch" HEAD notes
	for n in $(seq 1 "$WT_COUNT"); do
		p="$(slot_path "$n")"
		lock="$(lock_dir "$n")"
		if [[ ! -e "$p/.git" ]]; then
			printf '%-6s %-10s %-22s %-10s %s\n' "$n" "unmade" - - "$([[ -d "$lock" ]] && echo 'taken while being made')"
			continue
		fi
		local state=free t="" note=""
		if [[ -d "$lock" ]]; then
			state=taken
			t="$(sed -n 's/^task=//p' "$lock/info" 2> /dev/null) / $(sed -n 's/^branch=//p' "$lock/info" 2> /dev/null)"
			note="since $(sed -n 's/^taken=//p' "$lock/info" 2> /dev/null)"
		fi
		dirty "$p" && note="$note dirty"
		printf '%-6s %-10s %-22s %-10s %s\n' "$n" "$state" "${t:--}" "$(git -C "$p" rev-parse --short HEAD)" "$note"
	done
}

cmd_baseline() {
	local sub="${1:-list}"; shift || true
	mkdir -p "$ARTEFACTS_DIR"
	case "$sub" in
		publish)
			local tree="$MAIN_TREE" dev=0
			while (($#)); do
				case "$1" in
					--tree) tree="$2"; shift 2 ;;
					--include-dev) dev=1; shift ;;
					*) die "unknown option $1" ;;
				esac
			done
			[[ -d "$tree/bin" ]] || die "$tree/bin does not exist"
			if [[ -n "$(git -C "$tree" status --porcelain --untracked-files=no | head -1)" ]]; then
				die "$tree has uncommitted changes to tracked files: a baseline must be a commit"
			fi
			local commit full dst f count=0
			# The commit the editor says it was built from, not HEAD: a commit since the build would file old binaries under a new name.
			full="$("$tree/bin/godot.linuxbsd.editor.x86_64" --version 2> /dev/null | sed -n 's/.*\.\([0-9a-f]\{7,\}\)$/\1/p' | tail -1)" || true
			[[ -n "$full" ]] || die "$tree/bin has no editor that names its commit: build the editor first"
			full="$(git -C "$tree" rev-parse --verify --quiet "$full^{commit}")" || die "the editor in $tree/bin was built from a commit this repository does not have"
			git -C "$tree" merge-base --is-ancestor "$full" HEAD || die "the editor in $tree/bin was built from $full, which is not in this branch"
			commit="$(git -C "$tree" rev-parse --short=10 "$full")"
			local since
			since="$(git -C "$tree" show -s --format=%ct "$full")"
			dst="$ARTEFACTS_DIR/$commit"
			mkdir -p "$dst.tmp"
			for f in "$tree"/bin/godot.linuxbsd.editor.x86_64 "$tree"/bin/godot.linuxbsd.editor.double.x86_64 "$tree"/bin/wgsl_convert_cli \
				"$tree"/bin/godot.linuxbsd.template_*.x86_64 "$tree"/bin/godot.web.template_*.zip; do
				[[ -f "$f" ]] || continue
				if (("$(stat -c %Y "$f")" < since)); then
					echo "worktree_pool: left out $(basename "$f"): older than commit $commit" >&2
					continue
				fi
				cp --reflink=auto -p "$f" "$dst.tmp/"; count=$((count + 1))
			done
			if ((dev)) && [[ -f "$tree/bin/godot.linuxbsd.editor.dev.x86_64" ]]; then
				cp --reflink=auto -p "$tree/bin/godot.linuxbsd.editor.dev.x86_64" "$dst.tmp/"; count=$((count + 1))
			fi
			((count)) || { rm -rf "$dst.tmp"; die "nothing built in $tree/bin"; }
			{
				echo "commit=$full"
				echo "branch=$(git -C "$tree" rev-parse --abbrev-ref HEAD)"
				echo "published=$(date -Is)"
				echo "tree=$tree"
				echo "files:"; (cd "$dst.tmp" && stat -c '  %s %n' -- *)
			} > "$dst.tmp/MANIFEST"
			rm -rf "$dst"
			mv "$dst.tmp" "$dst"
			ln -sfn "$commit" "$ARTEFACTS_DIR/latest"
			echo "$dst ($count files)"
			cmd_baseline prune > /dev/null
			;;
		path)
			if [[ -n "${1:-}" ]]; then
				local d
				d="$(baselines | grep -m1 "/$1")" || true
				[[ -n "$d" ]] || die "no baseline for $1"
				echo "$d"
			else
				[[ -e "$ARTEFACTS_DIR/latest" ]] || die "no baseline published yet"
				(cd "$ARTEFACTS_DIR/latest" && pwd -P)
			fi
			;;
		list)
			local d
			while read -r d; do
				printf '%s  %s  %s\n' "$(basename "$d")" "$(sed -n 's/^published=//p' "$d/MANIFEST" 2> /dev/null)" "$(du -sh "$d" | cut -f1)"
			done < <(baselines)
			;;
		prune)
			local d i=0
			while read -r d; do
				i=$((i + 1))
				if ((i > ARTEFACTS_KEEP)); then
					[[ -f "$d/MANIFEST" ]] || continue # only folders this script made
					rm -r -- "${d%/}"
				fi
			done < <(baselines)
			;;
		*) die "baseline: publish | path | list | prune" ;;
	esac
}

case "${1:-}" in
	take) shift; cmd_take "$@" ;;
	give) shift; cmd_give "$@" ;;
	list) cmd_list ;;
	baseline) shift; cmd_baseline "$@" ;;
	*) sed -n '2,/^set -e/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//' ; exit 2 ;;
esac
