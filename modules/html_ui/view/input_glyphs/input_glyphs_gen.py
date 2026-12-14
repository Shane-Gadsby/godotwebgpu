"""Generates view/input_glyphs/input_glyph_data.gen.h from thirdparty/kenney_input_prompts (Kenney's Input Prompts, CC0).

Used by modules/html_ui/SCsub (build_input_glyph_header) and runnable by hand:
    python input_glyphs_gen.py [thirdparty/kenney_input_prompts out.gen.h]
The table maps (family, token) to the glyph's paths: the tokens are the ones HtmlInputGlyphs documents (a key's name, `mouse_left`,
`south`, `left_shoulder`, ...), and the vector files are the monochrome 64 x 64 ones: one white fill, which the view draws as
`currentColor`, plus a few accent paths (the highlighted direction on a D-pad, say) that keep their own colour. Only the files listed
here are in thirdparty/, so the engine carries about 118 KB of path data (18 KB brotli, 24 KB gzipped, which is what a web export ships) and a glyph is
only turned into elements when a prompt asks for it."""

import os
import re
import sys

# Gamepad glyphs by position, as Godot's JoyButton names them: south is the bottom face button (A on an Xbox pad, Cross on a
# PlayStation one, B on a Switch one). "generic" has no art of its own: any other pad is drawn with the Xbox set, as SDL's own
# standard layout is, and keeps its text labels.
XBOX = {
    "south": "xbox_button_a",
    "east": "xbox_button_b",
    "west": "xbox_button_x",
    "north": "xbox_button_y",
    "back": "xbox_button_view",
    "start": "xbox_button_menu",
    "guide": "xbox_guide",
    "left_shoulder": "xbox_lb",
    "right_shoulder": "xbox_rb",
    "left_trigger": "xbox_lt",
    "right_trigger": "xbox_rt",
    "left_stick": "xbox_ls",
    "right_stick": "xbox_rs",
    "dpad_up": "xbox_dpad_up",
    "dpad_down": "xbox_dpad_down",
    "dpad_left": "xbox_dpad_left",
    "dpad_right": "xbox_dpad_right",
    "misc1": "xbox_button_share",
    "left_stick_left": "xbox_stick_l_left",
    "left_stick_right": "xbox_stick_l_right",
    "left_stick_up": "xbox_stick_l_up",
    "left_stick_down": "xbox_stick_l_down",
    "right_stick_left": "xbox_stick_r_left",
    "right_stick_right": "xbox_stick_r_right",
    "right_stick_up": "xbox_stick_r_up",
    "right_stick_down": "xbox_stick_r_down",
}
PLAYSTATION = {
    "south": "playstation_button_cross",
    "east": "playstation_button_circle",
    "west": "playstation_button_square",
    "north": "playstation_button_triangle",
    "back": "playstation5_button_create",
    "start": "playstation5_button_options",
    "left_shoulder": "playstation_trigger_l1",
    "right_shoulder": "playstation_trigger_r1",
    "left_trigger": "playstation_trigger_l2",
    "right_trigger": "playstation_trigger_r2",
    "left_stick": "playstation_button_l3",
    "right_stick": "playstation_button_r3",
    "dpad_up": "playstation_dpad_up",
    "dpad_down": "playstation_dpad_down",
    "dpad_left": "playstation_dpad_left",
    "dpad_right": "playstation_dpad_right",
    "touchpad": "playstation5_touchpad",
    "misc1": "playstation5_button_mute",
    "left_stick_left": "playstation_stick_l_left",
    "left_stick_right": "playstation_stick_l_right",
    "left_stick_up": "playstation_stick_l_up",
    "left_stick_down": "playstation_stick_l_down",
    "right_stick_left": "playstation_stick_r_left",
    "right_stick_right": "playstation_stick_r_right",
    "right_stick_up": "playstation_stick_r_up",
    "right_stick_down": "playstation_stick_r_down",
}
SWITCH = {
    "south": "switch_button_b",
    "east": "switch_button_a",
    "west": "switch_button_y",
    "north": "switch_button_x",
    "back": "switch_button_minus",
    "start": "switch_button_plus",
    "guide": "switch_button_home",
    "left_shoulder": "switch_button_l",
    "right_shoulder": "switch_button_r",
    "left_trigger": "switch_button_zl",
    "right_trigger": "switch_button_zr",
    "left_stick": "switch_stick_l_press",
    "right_stick": "switch_stick_r_press",
    "dpad_up": "switch_dpad_up",
    "dpad_down": "switch_dpad_down",
    "dpad_left": "switch_dpad_left",
    "dpad_right": "switch_dpad_right",
    "left_stick_left": "switch_stick_l_left",
    "left_stick_right": "switch_stick_l_right",
    "left_stick_up": "switch_stick_l_up",
    "left_stick_down": "switch_stick_l_down",
    "right_stick_left": "switch_stick_r_left",
    "right_stick_right": "switch_stick_r_right",
    "right_stick_up": "switch_stick_r_up",
    "right_stick_down": "switch_stick_r_down",
}
MOUSE = {
    "mouse_left": "mouse_left",
    "mouse_right": "mouse_right",
    "mouse_middle": "mouse_scroll",
    "mouse_wheel_up": "mouse_scroll_up",
    "mouse_wheel_down": "mouse_scroll_down",
}
# Keyboard: the key's name as keycode_get_string() writes it (letters, digits and punctuation are the character itself).
KEYBOARD = {
    "Escape": "escape",
    "Tab": "tab",
    "Backspace": "backspace",
    "Enter": "enter",
    "Kp Enter": "numpad_enter",
    "Insert": "insert",
    "Delete": "delete",
    "Pause": "pause",
    "Print": "printscreen",
    "Home": "home",
    "End": "end",
    "Left": "arrow_left",
    "Up": "arrow_up",
    "Right": "arrow_right",
    "Down": "arrow_down",
    "PageUp": "page_up",
    "PageDown": "page_down",
    "Shift": "shift",
    "Ctrl": "ctrl",
    "Alt": "alt",
    "Meta": "win",
    "Windows": "win",
    "Command": "command",
    "Option": "option",
    "CapsLock": "capslock",
    "NumLock": "numlock",
    "ScrollLock": "scroll_lock",
    "Space": "space",
    "Menu": "function",
    ",": "comma",
    ".": "period",
    "/": "slash_forward",
    "\\": "slash_back",
    ";": "semicolon",
    "'": "apostrophe",
    "[": "bracket_open",
    "]": "bracket_close",
    "-": "minus",
    "=": "equals",
    "`": "tilde",
    "+": "plus",
    "*": "asterisk",
    ":": "colon",
    "!": "exclamation",
    "?": "question",
    "_": "underscore",
    "<": "bracket_less",
    ">": "bracket_greater",
    "^": "caret",
    '"': "quote",
}
for _c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ":
    KEYBOARD[_c] = _c.lower()
for _d in "0123456789":
    KEYBOARD[_d] = _d
for _f in range(1, 13):
    KEYBOARD[f"F{_f}"] = f"f{_f}"

# family -> (folder in thirdparty/kenney_input_prompts, file name prefix, tokens)
SETS = [
    ("keyboard", "keyboard", "keyboard_", KEYBOARD),
    ("mouse", "keyboard", "", MOUSE),
    ("xbox", "xbox", "", XBOX),
    ("playstation", "playstation", "", PLAYSTATION),
    ("switch", "switch", "", SWITCH),
]


def source_files():
    """(folder, file name) of every SVG the table uses, for copying them out of Kenney's pack."""
    files = []
    for family, folder, prefix, tokens in SETS:
        for token, name in tokens.items():
            files.append((folder, prefix + name + ".svg"))
    return sorted(set(files))


def _paths(svg_text):
    out = []
    for m in re.finditer(r"<path\b([^>]*)>", svg_text):
        attrs = m.group(1)
        d = re.search(r'\bd="([^"]*)"', attrs)
        fill = re.search(r'\bfill="([^"]*)"', attrs)
        if not d:
            continue
        colour = fill.group(1).upper() if fill else "#FFFFFF"
        out.append((
            "" if colour in ("#FFFFFF", "#FFF") else colour.lstrip("#"),
            re.sub(r"\s+", " ", d.group(1)).strip(),
        ))
    return out


def _bounds(paths):
    xs = []
    ys = []
    for _, d in paths:
        nums = [float(t) for t in re.findall(r"-?\d*\.?\d+", d)]
        xs += nums[0::2]
        ys += nums[1::2]
    return min(xs), min(ys), max(xs), max(ys)


def generate(root, out_path):
    entries = []
    lo = [1e9, 1e9]
    hi = [-1e9, -1e9]
    for family, folder, prefix, tokens in SETS:
        for token, name in tokens.items():
            path = os.path.join(root, folder, prefix + name + ".svg")
            with open(path, "r", encoding="utf-8") as f:
                paths = _paths(f.read())
            if not paths:
                raise RuntimeError("no path in " + path)
            x0, y0, x1, y1 = _bounds(paths)
            lo = [min(lo[0], x0), min(lo[1], y0)]
            hi = [max(hi[0], x1), max(hi[1], y1)]
            encoded = "\\n".join((fill + ":" + d) for fill, d in paths)
            entries.append((family, token, encoded))
    # One view box for the whole set, centred on the 64 grid, so a row of prompts has one height: the glyphs sit inside an 8 unit margin,
    # and the stick arrows reach out to 2 and 61.
    half = int(max(32 - lo[0], 32 - lo[1], hi[0] - 32, hi[1] - 32) + 0.999)
    x0 = y0 = 32 - half
    size = 2 * half
    out = [
        "// Generated by view/input_glyphs/input_glyphs_gen.py from thirdparty/kenney_input_prompts (CC0). Do not edit.\n"
    ]
    out.append("#pragma once\n\nnamespace HtmlUI {\n\n")
    out.append(f'static const char input_glyph_view_box[] = "{x0} {y0} {size} {size}";\n\n')
    out.append(
        'struct InputGlyphEntry {\n\tconst char *family;\n\tconst char *token;\n\tconst char *paths; // "<fill>:<d>" lines; an empty fill is currentColor\n};\n\n'
    )
    out.append("static const InputGlyphEntry input_glyph_table[] = {\n")
    for family, token, encoded in sorted(entries):
        tok = token.replace("\\", "\\\\").replace('"', '\\"')
        out.append(f'\t{{ "{family}", "{tok}", "{encoded}" }},\n')
    out.append("};\n\n} // namespace HtmlUI\n")
    text = "".join(out)
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    if os.path.exists(out_path):
        with open(out_path, "r", encoding="utf-8") as f:
            if f.read() == text:
                return
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def build_input_glyph_header(target, source, env):
    generate(os.path.dirname(str(source[0])), str(target[0]))


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    args = sys.argv[1:] or [
        os.path.join(here, "..", "..", "..", "..", "thirdparty", "kenney_input_prompts"),
        os.path.join(here, "input_glyph_data.gen.h"),
    ]
    generate(args[0], args[1])
