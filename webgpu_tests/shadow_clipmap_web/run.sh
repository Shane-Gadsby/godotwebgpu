#!/usr/bin/env bash
# Cached directional shadow clipmaps on the web (TASKS.md 2.89, board task 157): the scene shader's clipmap lookup and its
# binding-46 depth array are compiled in only for a project that uses the clipmaps
# (RendererRD::SceneFeatureTextures::SHADOW_CLIPMAP, 4.122), and the result is the native Vulkan result.
#
#   webgpu_tests/shadow_clipmap_web/run.sh [<scratch_dir>]       needs the editor and the release nothreads web template, a real GPU
#
# 1. exports project/ (a 3 km road of tall posts under a low sun, a dozen-texture material on some, a moving caster,
#    Viewport.shadow_clipmap_quality set) and a control, project_noclipmap/ (the same scene with every clipmap line
#    removed), both with the shader baker, under Xvfb
# 2. the gate, both ways: the exported setting rendering/webgpu/scene_feature_textures names Shadow Clipmaps for the first
#    and is 0 for the control (read back in Chrome); shadow_clipmap_depth_texture is in the first's baked scene shader and
#    not in the control's
# 3. real-GPU Chrome runs both with no WebGPU validation error, reports is_shadow_clipmap_supported() and the largest
#    fragment stage texture count; the clipmap's memory is read back from the engine
# 4. native vs web stills (near, far), written as scratch/shots/<mode>_native_left_web_right.png, with pixel numbers; the
#    web picture must be within NW_MAX (RMSE, default 0.008) of native, closer to native than to the web's own cascades
#    (the control), and must differ from the cascades
# The web template must be built from the editor's sources: a different commit that changes engine code between the two
# fails the run (task 1177: a day-old template drew a sized sun's clipmap shadows hard, while the fresh one had been
# built in another flavour)
# 5. VIDEO=1 also records ~8 s H.264 videos of the camera flying down the road, native and web
# Takes the GPU: hold `pb lock gpu` first. Prints SHADOW_CLIPMAP_WEB OK / SHADOW_CLIPMAP_WEB FAILED as its last line.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
Q="${Q:-2}"
# How far the web picture may be from native. A matching template gives 0.0001 to 0.005; a stale one gave 0.011.
NW_MAX="${NW_MAX:-0.008}"
# The sun's angular size in degrees; above 0 the maps are traced (task 1131).
SIZE="${SIZE:-0}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE"; exit 1; }
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
if [[ -z "${SHADOW_CLIPMAP_WEB_INNER:-}" ]]; then
	SHADOW_CLIPMAP_WEB_INNER=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
failed=0
fail() { echo "FAIL: $*"; failed=1; }

export_project() { # <name> <project dir> <out dir>
	local out="$3"
	mkdir -p "$out"
	cat > "$2/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$out/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=1
PRESET
	"$EDITOR" --headless --path "$2" --import >/dev/null 2>&1 || true
	"$EDITOR" --rendering-driver vulkan --path "$2" --export-release "WebGPU" "$out/index.html" >"$SCRATCH/export_$1.log" 2>&1 || fail "export $1 (see $SCRATCH/export_$1.log)"
	[[ -f "$out/index.wasm" ]] || { echo "no export in $out"; echo "SHADOW_CLIPMAP_WEB FAILED"; exit 1; }
}

rmse() { # <a.png> <b.png> -> the root mean square difference as a fraction of full scale
	compare -metric RMSE "$1" "$2" null: 2>&1 | sed -E 's/.*\(([0-9.e+-]+)\).*/\1/'
}
# Whether $1 < $2 (floats)
lt() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a < b) }'; }

C="$SCRATCH/project"
N="$SCRATCH/project_noclipmap"
rm -rf "$C" "$N" "$SCRATCH/export_clipmap" "$SCRATCH/export_noclipmap"
cp -r "$HERE/project" "$C"
cp -r "$HERE/project" "$N"
sed -i '/#C$/d' "$N/main.gd"
grep -rIl "clipmap_quality" "$N" --exclude=export_presets.cfg && fail "the control project still names the clipmaps"
export_project clipmap "$C" "$SCRATCH/export_clipmap"
export_project noclipmap "$N" "$SCRATCH/export_noclipmap"

# The gate: what the baked shaders hold.
for v in clipmap noclipmap; do
	if grep -rlaq "shadow_clipmap_depth_texture" "$SCRATCH/export_$v"; then echo "$v: the baked scene shader has shadow_clipmap_depth_texture"; else echo "$v: no shadow_clipmap_depth_texture in any exported file"; fi
done
grep -rlaq "shadow_clipmap_depth_texture" "$SCRATCH/export_clipmap" || fail "the clipmap export holds no scene shader with the clipmap (setting not injected, or the baker did not see it)"
grep -rlaq "shadow_clipmap_depth_texture" "$SCRATCH/export_noclipmap" && fail "the control export's scene shader has shadow_clipmap_depth_texture: the gate is open without clipmaps"

mkdir -p "$SCRATCH/shots/cascades"
for v in clipmap noclipmap; do
	out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_$v" --query "?mode=near&q=$Q&size=$SIZE" --wait FROZEN 2>&1)"
	echo "== $v (web)"; echo "$out"
	grep -q "^errors 0" <<<"$out" || fail "$v: errors in Chrome"
done
# Both banners end in the commit they were built from: "... custom_build.<hash>".
editor_hash="$("$EDITOR" --version | sed -nE 's/.*\.([0-9a-f]{9}).*/\1/p')"
template_hash="$(sed -nE 's/^Godot Engine v.*custom_build\.([0-9a-f]{9}).*/\1/p' <<<"$out" | head -1)"
echo "BUILD editor $editor_hash, web template $template_hash"
if [[ -z "$editor_hash" || -z "$template_hash" ]]; then
	fail "no build commit for the editor or the web template"
elif [[ "$editor_hash" != "$template_hash" ]] && ! git -C "$REPO" diff --quiet "$template_hash" "$editor_hash" -- core scene servers drivers modules platform/web; then
	fail "the web template ($template_hash) is not built from the editor's engine sources ($editor_hash): rebuild it ($TEMPLATE)"
fi
out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_clipmap" --query "?mode=near&q=$Q&size=$SIZE" --wait FROZEN 2>&1)"
grep -q "SHADOWCLIPMAP supported=true quality=$Q setting=8" <<<"$out" || fail "the clipmap export does not report supported=true quality=$Q setting=8"
out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_noclipmap" --query "?mode=near" --wait FROZEN 2>&1)"
grep -q "SHADOWCLIPMAP_SCENE setting=0" <<<"$out" || fail "the control export's setting is not 0"

# The phone cap (board task 157): in a phone or tablet browser every quality is made as Low. High asked for under an
# Android user agent must take Low's memory (13 layers of 1024 texels: 54525952 bytes), and under the desktop one more.
android_ua="Mozilla/5.0 (Linux; Android 15; motorola razr 60) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Mobile Safari/537.36"
out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_clipmap" --query "?mode=near&q=3" --wait FROZEN --ua "$android_ua" 2>&1)"
phone_bytes="$(grep -o "CLIPMAP_INFO [0-9]*" <<<"$out" | awk '{print $2}')"
out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_clipmap" --query "?mode=near&q=3" --wait FROZEN 2>&1)"
desk_bytes="$(grep -o "CLIPMAP_INFO [0-9]*" <<<"$out" | awk '{print $2}')"
echo "PHONE CAP: High under an Android user agent $phone_bytes bytes, on the desktop $desk_bytes bytes"
[[ -n "$phone_bytes" && "$phone_bytes" -le 60000000 ]] || fail "the phone cap: High under an Android user agent took ${phone_bytes:-no} bytes, not Low's"
[[ -n "$desk_bytes" && "$desk_bytes" -gt 200000000 ]] || fail "the phone cap: High on the desktop took ${desk_bytes:-no} bytes, so it is capped there too"

# Native vs web stills. The control's web picture is the cascades, which the clipmap must not look like.
nat="$("$EDITOR" --path "$C" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=near --q=$Q --size=$SIZE --out="$SCRATCH/shots" 2>&1)"
grep -q "SHADER ERROR" <<<"$nat" && fail "native shader error"
for m in near far; do
	"$EDITOR" --path "$C" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=$m --q=$Q --size=$SIZE --out="$SCRATCH/shots" >"$SCRATCH/native_$m.log" 2>&1
	grep -q "SHADER ERROR" "$SCRATCH/native_$m.log" && fail "native $m: shader error"
	node "$HERE/web_check.mjs" --dir "$SCRATCH/export_clipmap" --query "?mode=$m&q=$Q&size=$SIZE" --wait FROZEN --png "$SCRATCH/shots/web_${m}_q$Q.png" >"$SCRATCH/web_$m.log" 2>&1 || fail "web $m (see $SCRATCH/web_$m.log)"
	node "$HERE/web_check.mjs" --dir "$SCRATCH/export_noclipmap" --query "?mode=$m&size=$SIZE" --wait FROZEN --png "$SCRATCH/shots/web_${m}_cascades.png" >"$SCRATCH/web_${m}_cascades.log" 2>&1 || fail "web $m cascades (see $SCRATCH/web_${m}_cascades.log)"
	"$EDITOR" --path "$N" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=$m --size=$SIZE --out="$SCRATCH/shots/cascades" >"$SCRATCH/native_${m}_cascades.log" 2>&1
	nf="$SCRATCH/shots/native_${m}_q$Q.png"
	wf="$SCRATCH/shots/web_${m}_q$Q.png"
	if [[ -f "$nf" && -f "$wf" ]]; then
		convert "$nf" "$wf" +append "$SCRATCH/shots/${m}_native_left_web_right.png"
		cmp_nw="$(rmse "$nf" "$wf")"
		cmp_wc="$(rmse "$wf" "$SCRATCH/shots/web_${m}_cascades.png")"
		echo "PIXELS $m: native vs web clipmap $cmp_nw, web clipmap vs web cascades $cmp_wc (RMSE as a fraction of full scale)"
		lt "$cmp_nw" "$NW_MAX" || fail "$m: the web picture is $cmp_nw from native, over $NW_MAX"
		lt "$cmp_nw" "$cmp_wc" || fail "$m: the web clipmap picture is no closer to native than to the web's cascades"
	else
		fail "$m: a picture is missing ($nf, $wf)"
	fi
done

if [[ "${VIDEO:-0}" = 1 ]]; then
	mkdir -p "$SCRATCH/video"
	"$EDITOR" --path "$C" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 30 --write-movie "$SCRATCH/video/native.avi" --quit-after 240 -- --mode=video --q=$Q --size=$SIZE --fixed >"$SCRATCH/native_video.log" 2>&1
	node "$HERE/web_check.mjs" --dir "$SCRATCH/export_clipmap" --query "?mode=video&q=$Q&size=$SIZE" --wait VIDEO_START --video "$SCRATCH/video/web_raw" --seconds 8 >"$SCRATCH/web_video.log" 2>&1 || fail "web video (see $SCRATCH/web_video.log)"
	ffmpeg -y -loglevel error -i "$SCRATCH/video/native.avi" -c:v libx264 -pix_fmt yuv420p -movflags +faststart "$SCRATCH/video/native.mp4"
	raw="$(ls "$SCRATCH"/video/web_raw/*.webm 2>/dev/null | head -1)"
	# The recording starts when the page opens; keep the 8 s from the engine's first frames.
	start_ms="$(sed -n 's/^marker_at_ms //p' "$SCRATCH/web_video.log" | head -1)"
	[[ -n "$raw" ]] && ffmpeg -y -loglevel error -ss "$(awk -v ms="${start_ms:-0}" 'BEGIN { printf "%.2f", ms / 1000 }')" -i "$raw" -t 8 -c:v libx264 -pix_fmt yuv420p -movflags +faststart "$SCRATCH/video/web.mp4"
fi
if [[ $failed = 0 ]]; then echo "SHADOW_CLIPMAP_WEB OK"; else echo "SHADOW_CLIPMAP_WEB FAILED"; exit 1; fi
