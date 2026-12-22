#!/usr/bin/env bash
# The canvas group run cache (task 549, RendererCanvasRenderRD::_plan_canvas_group_run_cached): the plan of a run of filter groups and the
# hoist before it are kept from frame to frame while nothing they read has changed. pixel/group_run_cache/run.gd changes one thing of a page
# of filtered icons at a time (an icon moved, resized or turned, a filter taken off or changed, an icon hidden, the z of two boxes, the
# order in the tree, an icon added and removed, a clip, an opacity) and prints what the verbose log says of the plans for the frames after
# each change. This checks that
#   - each change a plan reads made a new plan on the first frame after it and none after that, and that a page left alone, or with only
#     the colour of a box changed, reused its plan on every frame;
#   - the pictures are the same as with the cache switched off (GODOT_NO_CANVAS_GROUP_RUN_CACHE=1), and
#   - with GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY=1, which plans every frame as well and reports a reused plan that differs from a new one,
#     no reused plan did.
# A plan whose list changed from one item on is resumed from there (task 559): the steps that move the first, a middle and the last icon
# must make a plan that went on from an item past the first ("of them resumed" in the log), and the verification run, which makes every
# plan from the first item as well and compares the two (every list, every checkpoint, the keys), must see no difference.
# (The page's icons are <img>s with drop-shadows, which draw with no group since task 548: the shots set GODOT_HTML_UI_IMG_SHADOW=0 to keep
# them groups, as tests/filter_group_run does.) Windowed under Xvfb on Vulkan Forward+ (about 1 minute).
#
#   run.sh [<godot editor binary>]
#   MUTATE=<field> run.sh     leaves a field out of the key (item, rect, transform, material, shader, flags, group, owner) and
#                             passes when the check then fails (and says which steps caught it)
#   MUTATE=all run.sh         does that for every field the page changes, and also checks the steps each field must be caught by
#   MUTATE_RESUME=<name,...> run.sh   makes the resume wrong in one way each (late, first, hoist, second, budget: see
#                             canvas_group_run_cache.cpp), with the verification on, and passes when it reports a plan that differs
#   MUTATE_RESUME=all run.sh  does that for each, and checks the steps each must be caught by
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
binary="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
work="$(mktemp -d)"
cfg="$(mktemp -d)"
trap 'rm -rf "$work" "$cfg"' EXIT
shot() { # <name> <env...>: both pages (HtmlView, RenderingServer), one log
	local name=$1
	shift
	mkdir -p "$work/$name"
	: >"$work/$name.log"
	for page in run rs; do
		XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent GODOT_HTML_UI_IMG_SHADOW=0 env "$@" \
			xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver vulkan \
			--rendering-method forward_plus --resolution 400x300 --disable-vsync --verbose -s res://group_run_cache/$page.gd -- --out "$work/$name/pics" 2>&1 |
			grep -E "^STEP\||^FRAME\||^Canvas group runs|^group_run_cache|SHADER ERROR|^ERROR|Canvas group run cache|^SCRIPT ERROR" | grep -v leaked >>"$work/$name.log"
	done
}
check() { # <name>: prints each step with what the log says of its plans, writes the failing ones to <name>.bad
	python3 -I - "$work" "$1" <<'PY'
import re, sys
work, name = sys.argv[1:3]
steps, cur, frame = [], None, 0
errors = []
for line in open("%s/%s.log" % (work, name)):
    line = line.rstrip("\n")
    if line.startswith("STEP|"):
        _, n, e = line.split("|")
        cur = {"name": n, "expect": e, "frames": [[0, 0, 0]], "ok": True, "why": ""}
        steps.append(cur)
    elif line.startswith("FRAME|") and cur:
        cur["frames"].append([0, 0, 0])
    elif line.startswith("Canvas group runs") and cur:
        m = re.search(r"(\d+) plans reused, (\d+) plans made(?:, (\d+) of them resumed)?", line)
        if m:
            cur["frames"][-1][0] += int(m.group(1))
            cur["frames"][-1][1] += int(m.group(2))
            cur["frames"][-1][2] += int(m.group(3) or 0)
    elif "Canvas group run cache" in line or line.startswith("ERROR") or "SHADER ERROR" in line:
        print("  log: " + line)
        errors.append(cur["name"] if cur else "(error)")
        steps.append({"name": "(error)", "expect": "-", "frames": [], "ok": False, "why": line})
bad = []
for s in steps:
    fr = s["frames"][:4]
    if s["expect"] == "-":
        bad.append(s["name"])
        continue
    if len(fr) < 4:
        s["ok"], s["why"] = False, "frames missing"
    first, rest = fr[0], fr[1:]
    if s["ok"] and s["expect"] in ("rebuild", "resume") and first[1] < 1:
        s["ok"], s["why"] = False, "the first frame after the change reused its plan (%d reused, %d made)" % tuple(first[:2])
    if s["ok"] and s["expect"] == "resume" and first[2] < 1:
        s["ok"], s["why"] = False, "the first frame made its plan from the first item, not from the change (%d made, %d resumed)" % tuple(first[1:])
    if s["ok"] and s["expect"] == "reuse" and not (first[1] == 0 and first[0] >= 1):
        s["ok"], s["why"] = False, "the first frame made a plan (%d reused, %d made)" % tuple(first[:2])
    if s["ok"] and s["expect"] != "-" and any(f[1] != 0 or f[0] < 1 for f in rest):
        s["ok"], s["why"] = False, "the page did not settle on a reused plan (%s)" % rest
    if not s["ok"]:
        bad.append(s["name"])
    print("  %-26s %-8s %-3s %s" % (s["name"], s["expect"], "ok" if s["ok"] else "BAD", s["why"]))
bad += [e for e in errors if e not in bad]
open("%s/%s.bad" % (work, name), "w").write("\n".join(bad))
sys.exit(1 if bad else 0)
PY
}
pics() { # <other>: the pictures of "on" against another run's
	python3 -I - "$work" "$1" <<'PY'
import glob, os, sys
from PIL import Image, ImageChops
work, other = sys.argv[1:3]
bad = 0
for p in sorted(glob.glob("%s/on/pics/*.png" % work)):
    q = "%s/%s/pics/%s" % (work, other, os.path.basename(p))
    if not os.path.exists(q) or ImageChops.difference(Image.open(p).convert("RGB"), Image.open(q).convert("RGB")).getbbox() is not None:
        print("  PICTURE DIFFERS: %s (against the %s run)" % (os.path.basename(p), other))
        bad += 1
sys.exit(1 if bad else 0)
PY
}
if [ -n "${MUTATE_RESUME:-}" ]; then
	# Expected: step names that must be caught (a reported difference between the plan resumed and one made from the first item).
	declare -A rmust=(
		[late]="move a middle icon,move the last icon"
		[first]="move a middle icon,move the last icon"
		[hoist]="move an icon,move a box" # (the hoist stops at the clipped box: the middle and last icons are past what it looks at)
		[second]="move a middle icon,move the last icon"
		[budget]="move a middle icon,move the last icon"
	)
	fields="$MUTATE_RESUME"
	[ "$fields" = all ] && fields="late first hoist second budget"
	rc=0
	for f in $fields; do
		shot "r_$f" GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY=1 GODOT_CANVAS_GROUP_RUN_CACHE_RESUME_MUTATE="$f"
		check "r_$f" >/dev/null
		caught="$(grep -vx "(error)" "$work/r_$f.bad" | sort -u | paste -sd,)"
		if [ -z "$caught" ]; then
			echo "group_run_cache: MUTATE_RESUME $f: NOT CAUGHT, the verification saw nothing wrong"
			rc=1
			continue
		fi
		missing=""
		IFS=',' read -ra want <<<"${rmust[$f]:-}"
		for w in "${want[@]}"; do
			[ -n "$w" ] && ! grep -qxF "$w" "$work/r_$f.bad" && missing="$missing [$w]"
		done
		if [ -n "$missing" ] && [ "$MUTATE_RESUME" = all ]; then
			echo "group_run_cache: MUTATE_RESUME $f: caught by: $caught, but not by:$missing"
			rc=1
		else
			echo "group_run_cache: MUTATE_RESUME $f: caught by: $caught"
		fi
	done
	exit $rc
fi
if [ -n "${MUTATE:-}" ]; then
	# Expected: step names that must be caught when the field is left out of the key.
	declare -A must=(
		[rect]="move an icon,move a box,move a child"
		[item]="z of items,z of items back"
		[group]="blur on,clip only"
		[material]="another material"
		[shader]="shader uses screen"
		[flags]="copy back buffer"
		[transform]="" # the page changes no transform without another field (the HTML ones change the items too), see TASKS.md
		[owner]=""
		[material_owner]=""
		[owner_material]=""
	)
	fields="$MUTATE"
	[ "$fields" = all ] && fields="rect item group material shader flags transform owner"
	rc=0
	for f in $fields; do
		shot "m_$f" GODOT_CANVAS_GROUP_RUN_CACHE_SKIP="$f"
		check "m_$f" >/dev/null
		caught="$(grep -vx "(error)" "$work/m_$f.bad" | sort -u | paste -sd,)"
		if [ -z "$caught" ]; then
			if [ -n "${must[$f]:-}" ] || [ "$MUTATE" != all ]; then
				echo "group_run_cache: MUTATE $f: NOT CAUGHT, no step failed without $f in the key"
				rc=1
			else
				echo "group_run_cache: MUTATE $f: no step changes only this field (the others carry it), not proven here"
			fi
			continue
		fi
		missing=""
		IFS=',' read -ra want <<<"${must[$f]:-}"
		for w in "${want[@]}"; do
			[ -n "$w" ] && ! grep -qxF "$w" "$work/m_$f.bad" && missing="$missing [$w]"
		done
		if [ -n "$missing" ] && [ "$MUTATE" = all ]; then
			echo "group_run_cache: MUTATE $f: caught by: $caught, but not by:$missing"
			rc=1
		else
			echo "group_run_cache: MUTATE $f: caught by: $caught"
		fi
	done
	exit $rc
fi
shot on X=1
shot off GODOT_NO_CANVAS_GROUP_RUN_CACHE=1
shot verify GODOT_CANVAS_GROUP_RUN_CACHE_VERIFY=1
bad=0
echo "group_run_cache: the cache on"
check on || bad=1
echo "group_run_cache: pictures against the cache off"
pics off || bad=1
echo "group_run_cache: pictures with verification (the plan of every frame compared with the reused one)"
pics verify || bad=1
grep -q "Canvas group run cache" "$work/verify.log" && bad=1
echo "group_run_cache: $([ $bad = 0 ] && echo PASS || echo FAIL)"
exit $bad
