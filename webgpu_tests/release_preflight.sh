#!/usr/bin/env bash
# Release preflight (task 666): run once before a pull request to main.
#
# It builds, side by side in pool worktrees and through the build queue (`bq run`, on CHI), the CI builds this machine can make, and
# runs the tests each one has, so a failure shows here and not three hours into a GitHub run. Flags come from
# .github/workflows/linux_builds.yml (SCONS_FLAGS and the matrix entries); change both together.
#
#   release     template_release, production=yes (LTO), dev_mode=yes: the whole unit suite (--test)       "Template (target=template_release)"
#   double      editor, precision=double webgpu=yes: the whole unit suite                                  "Editor with doubles"
#   no3d        template_debug, disable_3d=yes, every module on: the whole unit suite                      "Template debug without 3D"
#   minimal     template_release, modules off, everything disabled: the whole unit suite                   "Minimal template"
#   sanitizer   the GCC sanitizer editor (scu_build, precision=double, ASan, UBSan, lld): the link, and --version  "Editor with doubles and GCC sanitizers"
#   mono        the Mono editor (compiledb=yes): `--doctool` must change nothing (a setting with no ProjectSettings.xml entry, a class
#               with no description), then a clang pass over the C++ files changed since origin/main with
#               -Wconditional-uninitialized -Wsometimes-uninitialized, which is most of what MSVC's C4701 finds
#
# Not here: MSVC, macOS, iOS, Android, the clang and thread sanitizer editors, web templates (webgpu_tests/local_ci.sh and
# build-linux.sh do those), the C# assemblies, godot-cpp, the GDExtension checks, the project export tests.
# Also once before a release, by hand, on the PC with the Windows test VM: webgpu_tests/windows_browsers/run.sh (task 984).
#
# Usage:
#   webgpu_tests/release_preflight.sh [--only a,b] [--base <ref>] [--out <dir>] [--jobs N] [--timeout 120m] [--task <board id>] [--no-bq]
#   webgpu_tests/release_preflight.sh --list
#
# What it tests is the commit HEAD of the tree you run it from (uncommitted changes are not in it). Each variant takes a slot from
# misc/scripts/worktree_pool.sh and gives it back at the end (also after Ctrl-C). With every slot taken, use a pool of its own, whose
# trees then stay warm for the next run:   WT_PREFIX=pf- WT_COUNT=6 webgpu_tests/release_preflight.sh
# Output: one folder (default /mnt/109313D2109313D2/temp/preflight/<time>-<commit>) with a log per variant, summary.txt, and for
# `mono` the clang warnings (clang-uninit.txt). One summary line per variant on the screen. Exit status 1 when anything failed.
# A cold run is dominated by the sanitizer build (SCU, ASan: over an hour on a cold ccache); a warm one takes about 40 minutes.

set -uo pipefail

SELF="$(readlink -f "${BASH_SOURCE[0]}")"
SCRIPT_DIR="$(dirname "$SELF")"
REPO="$(git -C "$SCRIPT_DIR" rev-parse --show-toplevel)"
POOL="$REPO/misc/scripts/worktree_pool.sh"
BQ="${BQ:-/mnt/109313D2109313D2/applications/build-queue/bq}"

# CI's SCONS_FLAGS (linux_builds.yml); the sanitizer entry adds its own below.
COMMON="platform=linuxbsd dev_mode=yes module_text_server_fb_enabled=yes"
ALL_VARIANTS=(release double no3d minimal sanitizer mono)

variant_flags() { # name -> "target|scons flags|binary (relative to the tree)"
	case "$1" in
		release) echo "template_release|production=yes|bin/godot.linuxbsd.template_release.x86_64" ;;
		double) echo "editor|precision=double webgpu=yes|bin/godot.linuxbsd.editor.double.x86_64" ;;
		no3d) echo "template_debug|disable_3d=yes|bin/godot.linuxbsd.template_debug.x86_64" ;;
		minimal) echo "template_release|production=yes modules_enabled_by_default=no module_text_server_fb_enabled=no disable_3d=yes disable_advanced_gui=yes disable_physics_2d=yes disable_physics_3d=yes deprecated=no minizip=no brotli=no|bin/godot.linuxbsd.template_release.x86_64" ;;
		sanitizer) echo "editor|dev_build=yes scu_build=yes debug_symbols=no precision=double use_asan=yes use_ubsan=yes linker=lld ccflags=--param=asan-globals=0|bin/godot.linuxbsd.editor.dev.double.x86_64.san" ;;
		mono) echo "editor|module_mono_enabled=yes compiledb=yes|bin/godot.linuxbsd.editor.x86_64.mono" ;;
		*) return 1 ;;
	esac
}

fmt_secs() { printf '%dm%02ds' $(($1 / 60)) $(($1 % 60)); }

# ---------------------------------------------------------------------------------------------------------------------
# Worker: runs inside a pool tree (started by bq run). Writes <out>/<name>.log and <out>/<name>.steps ("label rc seconds note").
# ---------------------------------------------------------------------------------------------------------------------
worker() {
	local name="$1" tree="$2" out="$3" jobs="$4" base="$5"
	local log="$out/$name.log" steps="$out/$name.steps"
	local spec target flags bin
	spec="$(variant_flags "$name")" || exit 2
	IFS='|' read -r target flags bin <<< "$spec"
	cd "$tree" || exit 2
	: > "$steps"

	# step <label> <command...>: runs it with its output into the log, records the result. Returns the command's status.
	step() {
		local label="$1" t0=$SECONDS rc note=""
		shift
		echo "=== [$name] $label: $*" >> "$log"
		"$@" >> "$log" 2>&1
		rc=$?
		echo "=== [$name] $label exit $rc after $((SECONDS - t0)) s" >> "$log"
		if [[ "$label" == tests ]]; then
			note="$(grep -a 'test cases:' "$log" | tail -1 | sed 's/\x1b\[[0-9;]*m//g' | tr -s ' ' | cut -c1-80)"
		fi
		echo "$label $rc $((SECONDS - t0)) ${note:-}" >> "$steps"
		return $rc
	}
	skip() { echo "$1 skipped 0 $2" >> "$steps"; }

	local scons_cmd="source misc/scripts/ccache_env.sh && scons $COMMON target=$target $flags -j$jobs"
	# (The minimal entry's module_text_server_fb_enabled=no comes after CI's SCONS_FLAGS and wins, as in CI.)
	if ! step build bash -c "$scons_cmd"; then
		skip tests "no binary"
		return 1
	fi

	# Nothing a release could be made of may hold NVIDIA's code (misc/scripts/check_no_nvidia.py).
	step no-nvidia python3 -I misc/scripts/check_no_nvidia.py "$bin" || true

	case "$name" in
		release | double | no3d | minimal)
			# CI: `<bin> --version; <bin> --help; <bin> --headless --test`. Fonts: Arimo and Cousine are installed here already.
			step tests timeout 50m "$bin" --headless --test || true
			;;
		sanitizer)
			# Only the link is wanted here (CI also runs a project test on it, which takes an hour under ASan).
			step version "$bin" --version || true
			;;
		mono)
			# The Linux Mono job's class reference check (linux_builds.yml, "Check for class reference updates").
			# No display: the Mono editor opens a zenity dialog (".NET assemblies not found") and waits for ever when it finds one.
			step doctool bash -c '
				unset DISPLAY WAYLAND_DISPLAY
				timeout 20m "$1" --doctool --headless > "$2" 2>&1 < /dev/null
				git diff --color=never --exit-code || exit 1
				new="$(git ls-files --others --exclude-standard | grep "xml$")"
				if [ -n "$new" ]; then echo "New doc file missing in PR:"; echo "$new"; exit 1; fi' _ "$bin" "$out/mono-doctool.log"
			# The doctool rewrote files in this tree when it failed: put them back, the slot goes back to the pool.
			git checkout --quiet -- . 2> /dev/null || true
			git clean -fdq -- doc 'modules/*/doc_classes' 'platform/*/doc_classes' 'editor/*/doc_classes' 2> /dev/null || true
			step clang-uninit python3 -I "$SCRIPT_DIR/release_preflight_clang.py" "$tree" "$base" "$jobs" "$out/clang-uninit.txt" || true
			;;
	esac
	return 0
}

# ---------------------------------------------------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------------------------------------------------
if [[ "${1:-}" == --worker ]]; then
	shift
	worker "$@"
	exit $?
fi

only="" base="origin/main" out="" jobs=4 timeout="120m" task="" use_bq=1
while (($#)); do
	case "$1" in
		--only) only="$2"; shift 2 ;;
		--base) base="$2"; shift 2 ;;
		--out) out="$2"; shift 2 ;;
		--jobs) jobs="$2"; shift 2 ;;
		--timeout) timeout="$2"; shift 2 ;;
		--task) task="$2"; shift 2 ;;
		--no-bq) use_bq=0; shift ;;
		--list)
			for v in "${ALL_VARIANTS[@]}"; do echo "$v: $(variant_flags "$v")"; done
			exit 0
			;;
		-h | --help) sed -n '2,/^set -uo/p' "$SELF" | sed '$d'; exit 0 ;;
		*) echo "release_preflight: unknown option $1" >&2; exit 2 ;;
	esac
done

variants=("${ALL_VARIANTS[@]}")
if [[ -n "$only" ]]; then
	IFS=',' read -ra variants <<< "$only"
	for v in "${variants[@]}"; do variant_flags "$v" > /dev/null || { echo "release_preflight: unknown variant $v (--list)" >&2; exit 2; }; done
fi
[[ "$use_bq" == 0 || -x "$BQ" ]] || { echo "release_preflight: $BQ not found (use --no-bq to run here)" >&2; exit 2; }

commit="$(git -C "$REPO" rev-parse HEAD)"
[[ -n "$(git -C "$REPO" status --porcelain --untracked-files=no)" ]] && echo "release_preflight: note: uncommitted changes in $REPO are not tested (the commit is)" >&2
git -C "$REPO" rev-parse --verify --quiet "$base^{commit}" > /dev/null || { echo "release_preflight: base $base does not exist (git fetch origin main?)" >&2; exit 2; }
start_ts="$(date +%s)"
[[ -n "$out" ]] || out="/mnt/109313D2109313D2/temp/preflight/$(date +%Y%m%d-%H%M%S)-$(git -C "$REPO" rev-parse --short=10 HEAD)"
mkdir -p "$out"
echo "release_preflight: commit $(git -C "$REPO" rev-parse --short=10 HEAD), changes since $base, logs in $out"

declare -A tree_of
pids=()
cleanup() {
	local v
	for v in "${!tree_of[@]}"; do "$POOL" give "${tree_of[$v]}" > /dev/null 2>&1 || echo "release_preflight: could not give back ${tree_of[$v]} (git -C ${tree_of[$v]} status)" >&2; done
}
trap cleanup EXIT
# An interrupt stops this script's waiting and gives the slots back; a job already in the queue keeps going (bq ls, bq cancel).
trap 'echo "release_preflight: interrupted (bq ls shows jobs still queued or running)" >&2; kill "${pids[@]}" 2> /dev/null; exit 130' INT TERM

# A pool of its own (WT_PREFIX other than wt-) keeps a variant in its slot between runs, so the next run is incremental.
pinned=0
[[ "${WT_PREFIX:-wt-}" != wt- ]] && pinned=1
i=0
for v in "${variants[@]}"; do
	i=$((i + 1))
	slot_args=()
	((pinned)) && slot_args=(--slot "$i")
	if ! path="$("$POOL" take "preflight-$v" "${slot_args[@]}" 2>> "$out/$v.log")"; then
		echo "FAIL  $v: no free pool slot (misc/scripts/worktree_pool.sh list; or WT_PREFIX=pf- WT_COUNT=6 for a pool of its own)"
		echo "take 1 0 no free pool slot" > "$out/$v.steps"
		continue
	fi
	tree_of[$v]="$path"
	git -C "$path" checkout --detach --quiet "$commit" 2>> "$out/$v.log" || { echo "FAIL  $v: could not check out $commit in $path"; echo "take 1 0 checkout failed" > "$out/$v.steps"; unset 'tree_of[$v]'; "$POOL" give "$path" > /dev/null 2>&1; }
done

for v in "${!tree_of[@]}"; do
	path="${tree_of[$v]}"
	if ((use_bq)); then
		task_args=()
		[[ -n "$task" ]] && task_args=(--task "$task")
		"$BQ" run --cpus "$jobs" --timeout "$timeout" --cwd "$path" --title "preflight $v" "${task_args[@]}" --wait -- \
			bash "$SELF" --worker "$v" "$path" "$out" "$jobs" "$base" > "$out/$v.bq" 2>&1 &
	else
		(cd "$path" && bash "$SELF" --worker "$v" "$path" "$out" "$jobs" "$base" > "$out/$v.bq" 2>&1) &
	fi
	pids+=($!)
	echo "release_preflight: started $v in $path"
done
for p in "${pids[@]}"; do wait "$p" || true; done

# Summary: one line per variant.
failed=0
{
	echo "release preflight: commit $(git -C "$REPO" rev-parse --short=10 HEAD), $(( ($(date +%s) - start_ts) / 60 )) minutes, logs in $out"
	for v in "${variants[@]}"; do
		if [[ ! -s "$out/$v.steps" ]]; then
			echo "FAIL  $v: nothing ran (see $out/$v.bq)"; failed=1; continue
		fi
		line="" status=PASS
		while read -r label rc secs note; do
			if [[ "$rc" == skipped ]]; then line+="  $label skipped ($note)"; continue; fi
			if [[ "$rc" != 0 ]]; then status=FAIL; line+="  $label FAILED ($(fmt_secs "$secs"))"; else line+="  $label ok ($(fmt_secs "$secs")${note:+, $note})"; fi
		done < "$out/$v.steps"
		[[ "$status" == FAIL ]] && failed=1
		printf '%-5s %-10s%s\n' "$status" "$v" "$line"
	done
	if [[ -f "$out/clang-uninit.txt" ]]; then
		echo "clang -Wconditional-uninitialized / -Wsometimes-uninitialized: $(head -1 "$out/clang-uninit.txt") (details in clang-uninit.txt)"
	fi
	echo "not run here: webgpu_tests/windows_browsers/run.sh (Windows Chrome and Firefox, once before a release; needs the WebGL 2 template)"
} | tee "$out/summary.txt"
exit $failed
