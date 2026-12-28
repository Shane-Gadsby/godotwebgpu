#!/usr/bin/env bash
# White furnace test (project/furnace.gd, task 1101): no surface loses or invents light under a uniform white sky.
#
#   ./run.sh [editor] [picture folder]
#
# Forward+, Mobile and Compatibility, with rendering/shading/diffuse_energy_preservation on (every row 1.00 +/- 0.01)
# and left out of project.godot (the uncoated dielectrics gain light, and metals and the black rows' specular are the
# same as with it on). The eon_ rows and the last check cover DIFFUSE_OREN_NAYAR (task 1110). The Vulkan methods run on lavapipe and Compatibility on llvmpipe unless VK_ICD_FILENAMES says
# otherwise, so they need no GPU and no lock. web.sh runs the same project in a browser.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../lib/silent.sh"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }
export VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
status=0
for method in forward_plus mobile gl_compatibility; do
    driver=vulkan
    [[ "$method" == gl_compatibility ]] && driver=opengl3
    for setting in on off; do
        cp -r "$HERE/project" "$tmp/$method-$setting"
        if [[ "$setting" == on ]]; then
            printf '\n[rendering]\n\nshading/diffuse_energy_preservation=true\n' >> "$tmp/$method-$setting/project.godot"
        fi
        args=()
        if [[ -n "$OUT" ]]; then
            mkdir -p "$OUT/$method-$setting"
            args=(-- "$(cd "$OUT/$method-$setting" && pwd)")
        fi
        env -u WAYLAND_DISPLAY xvfb-run -a -s "-screen 0 1920x1080x24" timeout 600 "$EDITOR" --path "$tmp/$method-$setting" \
            --rendering-driver "$driver" --rendering-method "$method" --audio-driver Dummy "${args[@]}" > "$tmp/$method-$setting.log" 2>&1 || true
        echo "== $method, preservation $setting"
        grep -E "^(ADAPTER|RESULT|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR)" "$tmp/$method-$setting.log" || true
        grep -q "DONE failures=0" "$tmp/$method-$setting.log" || status=1
    done
    # The setting only takes from the diffuse part: metals and surfaces with no diffuse must not change at all.
    if diff <(grep -E "^RESULT (metal|gold|black)" "$tmp/$method-on.log") <(grep -E "^RESULT (metal|gold|black)" "$tmp/$method-off.log"); then
        echo "PASS $method: metal and black rows are the same with the setting on and off"
    else
        echo "FAIL $method: metal or black rows change with the setting"
        status=1
    fi
done
exit $status
