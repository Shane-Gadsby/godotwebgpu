#!/usr/bin/env bash
# The error threshold's cost and picture (TASKS.md 2.72, board task 146): the rock flight (576 rocks of 3.2 M triangles,
# the sun's four cascades) and the skinned crowd (100 characters of 482 K), at each camera threshold with the shadows at
# 1 texel and at each shadow threshold with the camera at 1 pixel.
#
# At 1 px and 1 texel the engine's cluster caps are too small for this scene: the sun's cascades want more clusters of a
# close rock than max_clusters_per_shadow_view (2048) lets a shadow view draw, so every shadow cull of the flight leaves
# about 2,400 clusters out, and a rock that fills the screen wants more than max_clusters_per_instance (4096), so it shows
# holes for a few frames. Which clusters go depends on the order of the GPU's atomics, so the picture changes from run to
# run. So every arm runs with both caps at CAP (65536; empty for the engine's own), through a copy of this project with an
# override.cfg, and the arm d1 (1 px, 1 texel, the engine's defaults) shows what the defaults give.
#
#   ./threshold_sweep.sh [editor binary]     under xvfb-run -a -s "-screen 0 1920x1080x24"; hold the GPU lock
#
# Env: OUT=dir (kept; default a new folder under /tmp)  PARTS=time,pictures,video  ROUNDS=2  CAM="1 1.5 2 3 4 6"
#      SHADOW="2 4"  CAP=65536  VIDEO_ARMS="c1 c2 c4 s2 d1"  FLIGHT_FRAMES=3000  CROWD_FRAMES=1500
#
# time: GPU stamps (--gpu-profile; the shadow draws are the stamp "Virtual Geometry Shadow Cull Done" to the next, the mean of the one-second samples after the first two) and the viewport's GPU time, every
#       arm once per round, the rounds interleaved, in a quarter-size window (trap 126). Writes time.tsv.
# pictures: the same frames at every arm at 1920 x 1080 (in the quarter-size window too: only the shown copy is small) with every page resident (GODOT_VG_STREAMING=0, so only the
#       threshold differs): six frames of the flight, a close-up of the shadows on the ground, a frame of the crowd. Each is
#       compared with the 1 px arm (threshold_compare.py: RMSE, worst block, share of pixels off by over 8/255). Writes
#       pictures.tsv.
# video: 240 consecutive flight frames for VIDEO_ARMS, H.264, and the frame to frame change of the difference from 1 px.
#
# Checks (exit 1 when one fails): two runs of the 1 px arm give the same pictures (so a difference is the threshold's); the
# drawn triangles fall as the camera threshold rises; the pictures move away from 1 px as it rises (6 px further than 1.5);
# and the two fastest timing rounds of each arm agree within 10% on the viewport's GPU time (time_median.tsv has the medians).
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}" ]] || { echo "needs a display (run under xvfb-run)"; exit 1; }
unset WAYLAND_DISPLAY
OUT="${OUT:-$(mktemp -d /tmp/vg_threshold.XXXXXX)}"
mkdir -p "$OUT"
PARTS="${PARTS:-time,pictures,video}"
ROUNDS="${ROUNDS:-2}"
CAM="${CAM:-1 1.5 2 3 4 6}"
SHADOW="${SHADOW:-2 4}"
VIDEO_ARMS="${VIDEO_ARMS:-c1 c2 c4 s2 d1}"
CAP="${CAP-65536}"
FLIGHT_FRAMES="${FLIGHT_FRAMES:-3000}"
CROWD_FRAMES="${CROWD_FRAMES:-1500}"
CMP="python3 $HERE/threshold_compare.py"
export XDG_DATA_HOME="$OUT/data" XDG_CONFIG_HOME="$OUT/config" XDG_CACHE_HOME="$OUT/cache"
# Two copies of the project: proj with the raised caps (when CAP is set), proj_default as the engine has it. The
# user:// folder goes by the project's name, so both find the same rock.
for d in proj proj_default; do
    rm -rf "${OUT:?}/$d"; mkdir -p "$OUT/$d"
    cp "$HERE"/*.gd "$HERE"/*.tscn "$HERE"/project.godot "$OUT/$d/"
done
if [[ -n "$CAP" ]]; then
    printf '[rendering]\nvirtual_geometry/max_clusters_per_shadow_view=%s\nvirtual_geometry/max_clusters_per_instance=%s\n' "$CAP" "$CAP" >"$OUT/proj/override.cfg"
fi
PROJ="$OUT/proj"
run() { "$EDITOR" --path "$PROJ" --rendering-driver vulkan "$@"; }
part() { [[ ",$PARTS," == *",$1,"* ]]; }
fail=0
check() { if [[ "$2" == ok ]]; then echo "PASS: $1"; else echo "FAIL: $1"; fail=1; fi; }

# The arms: cN is the camera at N pixels (shadows at 1), sN the shadows at N texels (camera at 1).
ARMS=()
for c in $CAM; do ARMS+=("c$c"); done
for s in $SHADOW; do ARMS+=("s$s"); done
[[ -n "$CAP" ]] && ARMS+=("d1")
arm_args() { case "$1" in c*) echo "thr=${1#c} thrs=1";; s*) echo "thr=1 thrs=${1#s}";; d*) echo "thr=1 thrs=1";; esac; }
arm_proj() { case "$1" in d*) echo "$OUT/proj_default";; *) echo "$OUT/proj";; esac; }

# The big rock (detail 900, 3.2 M triangles) with its page file, built once into this folder's user://.
if [[ ! -s "$OUT/data/godot/app_userdata/vg_test/big.res" ]]; then
    run --resolution 640x360 -- mode=vg mesh=big n=2 frames=20 rebuild=1 pages=1 detail=900 >"$OUT/big.log" 2>&1 || true
fi
ls "$OUT"/data/godot/app_userdata/vg_test/big.res >/dev/null 2>&1 || { echo "the big rock was not built (see $OUT/big.log)"; exit 1; }

FLIGHT="mode=vg mesh=big n=24 spacing=8 flight=4 shadows=1 info=0"
CROWD="mode=vg n=10 detail=200 shadows=1"
field() { sed -n "s/.*$2=\([0-9.]*\).*/\1/p" "$1" | tail -1; }
stamp() { sed -n "s/^$2=//p" "$1"; } # profile file, stamp name

if part time; then
    echo "== timing: ${#ARMS[@]} arms, $ROUNDS rounds"
    for ((r = 1; r <= ROUNDS; r++)); do
        for a in "${ARMS[@]}"; do
            # shellcheck disable=SC2046
            PROJ="$(arm_proj "$a")" GODOT_VG_STATS=1 run --gpu-profile -- $FLIGHT frames="$FLIGHT_FRAMES" small=1 $(arm_args "$a") >"$OUT/t_flight_${a}_r$r.log" 2>&1 || true
            # shellcheck disable=SC2046
            PROJ="$(arm_proj "$a")" GODOT_VG_STATS=1 run res://skinned.tscn --gpu-profile -- $CROWD frames="$CROWD_FRAMES" small=1 $(arm_args "$a") >"$OUT/t_crowd_${a}_r$r.log" 2>&1 || true
            for s in flight crowd; do
                $CMP profile "$OUT/t_${s}_${a}_r$r.log" >"$OUT/t_${s}_${a}_r$r.prof" || true
                echo "round $r $s $a: viewport GPU $(field "$OUT/t_${s}_${a}_r$r.log" gpu_ms) ms, triangles $(field "$OUT/t_${s}_${a}_r$r.log" primitives_reported)"
            done
        done
    done
    {
        printf "scene\tarm\tround\tviewport_ms\ttriangles\tprepass\tshadow_draws\topaque\tcull\tshadow_cull\n"
        for s in flight crowd; do for a in "${ARMS[@]}"; do for ((r = 1; r <= ROUNDS; r++)); do
            p="$OUT/t_${s}_${a}_r$r.prof"
            printf "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n" "$s" "$a" "$r" "$(field "$OUT/t_${s}_${a}_r$r.log" gpu_ms)" \
                "$(field "$OUT/t_${s}_${a}_r$r.log" primitives_reported)" \
                "$(stamp "$p" "Render Depth Pre-Pass")" "$(stamp "$p" "Virtual Geometry Shadow Cull Done")" \
                "$(stamp "$p" "Render Opaque Pass")" \
                "$(stamp "$p" "Virtual Geometry Cull")" "$(stamp "$p" "Virtual Geometry Shadow Cull")"
        done; done; done
    } >"$OUT/time.tsv"
    column -t -s $'\t' "$OUT/time.tsv"
    # The median of the rounds, per arm and column.
    python3 - "$OUT/time.tsv" >"$OUT/time_median.tsv" <<'PY'
import statistics, sys
rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[1])]
head, rows = rows[0], rows[1:]
print("\t".join(head[:2] + ["rounds"] + head[3:]))
keys = []
for r in rows:
    if (r[0], r[1]) not in keys:
        keys.append((r[0], r[1]))
for k in keys:
    g = [r for r in rows if (r[0], r[1]) == k]
    cols = []
    for i in range(3, len(head)):
        v = [float(r[i]) for r in g if r[i]]
        cols.append(f"{statistics.median(v):.3f}" if v else "")
    print("\t".join([k[0], k[1], str(len(g))] + cols))
PY
    column -t -s $'\t' "$OUT/time_median.tsv"
    # The GPU's clock follows its load, and on a shared machine a whole run now and then comes out slow in every pass
    # alike. The two fastest rounds of each arm must agree, or the machine was too busy for any number here (trap 2.72-d).
    worst="$(awk -F'\t' 'NR>1 {k=$1" "$2; v[k]=v[k]" "$4} END {w=0; for (k in v) {n=split(v[k],x," "); a=1e9; b=1e9; for(i=1;i<=n;i++){if(x[i]<a){b=a; a=x[i]} else if(x[i]<b) b=x[i]} if (n>1 && a>0 && (b-a)/a>w) w=(b-a)/a} printf "%.3f", w}' "$OUT/time.tsv")"
    awk "BEGIN{exit !(${worst:-1} < 0.10)}" && r=ok || r=bad; check "the two fastest rounds of every arm agree on the viewport's GPU time (worst spread ${worst})" $r
    # Fewer triangles at every step up of the camera threshold, on both scenes.
    for s in flight crowd; do
        prev=""; mono=ok
        for c in $CAM; do
            t="$(field "$OUT/t_${s}_c${c}_r1.log" primitives_reported)"
            [[ -n "$prev" ]] && ! awk "BEGIN{exit !(${t:-0} < ${prev})}" && mono=bad
            prev="${t:-0}"
        done
        check "$s: the drawn triangles fall as the camera threshold rises" $mono
    done
fi

if part pictures; then
    echo "== pictures"
    mkdir -p "$OUT/pic"
    shots() { # name, args
        local name="$1"; shift
        mkdir -p "$OUT/pic/$name"
        # shellcheck disable=SC2068
        GODOT_VG_STREAMING=0 run -- small=1 $FLIGHT frames=2600 seq="$OUT/pic/$name" seqn=2600 every=500 $@ >"$OUT/pic/${name}_flight.log" 2>&1 || true
        # shellcheck disable=SC2068
        GODOT_VG_STREAMING=0 run -- small=1 mode=vg mesh=big n=24 spacing=8 shadows=1 info=0 closeup=1 frames=20 shot="$OUT/pic/$name/closeup.png" $@ >"$OUT/pic/${name}_closeup.log" 2>&1 || true
        # shellcheck disable=SC2068
        run res://skinned.tscn -- small=1 $CROWD frames=20 shot="$OUT/pic/$name/crowd.png" $@ >"$OUT/pic/${name}_crowd.log" 2>&1 || true
    }
    for a in "${ARMS[@]}"; do
        # shellcheck disable=SC2046
        PROJ="$(arm_proj "$a")" shots "$a" $(arm_args "$a")
    done
    shots c1_again thr=1 thrs=1
    {
        printf "arm\tframe\trmse\tblock\toff\n"
        for a in "${ARMS[@]}" c1_again; do
            for f in "$OUT/pic/c1"/*.png; do
                n="$(basename "$f" .png)"
                [[ -s "$OUT/pic/$a/$n.png" ]] || { printf "%s\t%s\tmissing\n" "$a" "$n"; continue; }
                read -r rm bl of < <($CMP pair "$f" "$OUT/pic/$a/$n.png" | sed 's/VGTHR rmse=\([0-9.]*\) block=\([0-9.]*\) off=\([0-9.]*\)/\1 \2 \3/')
                printf "%s\t%s\t%s\t%s\t%s\n" "$a" "$n" "$rm" "$bl" "$of"
            done
        done
    } >"$OUT/pictures.tsv"
    column -t -s $'\t' "$OUT/pictures.tsv"
    nshots="$(find "$OUT/pic/c1" -name '*.png' | wc -l)"
    [[ "$nshots" -ge 8 ]] && ! grep -q missing "$OUT/pictures.tsv" && r=ok || r=bad; check "every arm has its pictures (${nshots} at 1 px)" $r
    again="$(awk -F'\t' '$1=="c1_again" && $3>w {w=$3} END {printf "%.5f", w+0}' "$OUT/pictures.tsv")"
    awk "BEGIN{exit !(${again} < 0.002)}" && r=ok || r=bad; check "two runs at 1 px give the same pictures (worst RMSE ${again})" $r
    mean_of() { awk -F'\t' -v a="$1" '$1==a && $2 ~ /^f/ {s+=$3; n++} END {printf "%.5f", n ? s/n : 0}' "$OUT/pictures.tsv"; }
    lo="$(mean_of c1.5)"; hi="$(mean_of c6)"
    awk "BEGIN{exit !(${hi} > ${lo} && ${lo} > ${again})}" && r=ok || r=bad; check "the flight moves away from 1 px as the threshold rises (1.5 px ${lo}, 6 px ${hi}, 1 px again ${again})" $r
fi

if part video; then
    echo "== video"
    mkdir -p "$OUT/vid"
    for a in $VIDEO_ARMS; do
        rm -rf "$OUT/vid/$a"; mkdir -p "$OUT/vid/$a"
        # shellcheck disable=SC2046
        PROJ="$(arm_proj "$a")" GODOT_VG_STREAMING=0 run -- small=1 $FLIGHT frames=240 seq="$OUT/vid/$a" seqn=240 every=1 $(arm_args "$a") >"$OUT/vid/${a}.log" 2>&1 || true
        ffmpeg -v error -y -framerate 60 -i "$OUT/vid/$a/f%04d.png" -c:v libx264 -crf 16 -pix_fmt yuv420p -movflags +faststart "$OUT/vid/flight_$a.mp4"
    done
    for a in $VIDEO_ARMS; do
        [[ "$a" == c1 ]] && continue
        echo "$a: $($CMP seq "$OUT/vid/c1" "$OUT/vid/$a")"
    done
fi
echo "results in $OUT"
exit $fail
