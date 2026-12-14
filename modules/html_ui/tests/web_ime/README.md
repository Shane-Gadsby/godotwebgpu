# Web IME and virtual keyboard test

A web export of an `HtmlView` with two text fields, driven in real Chrome (headed, real GPU) through the DevTools
protocol, so the browser's own IME machinery runs: `Input.imeSetComposition` fires `compositionstart` and
`compositionupdate` on the element the engine keeps focused for IME input, and `Input.insertText` ends the composition
with the committed text. `run_tests.mjs` then checks what the engine published to `window.__ime`
(`project/main.gd`).

What it proves:

- while composing, the field's value does not change and no `input` event fires; the engine reports the pre-edit text;
- the candidate window's anchor (the IME element's position, set by `DisplayServer.window_set_ime_position`) is at the
  caret, inside the field;
- the commit puts the text in the value, fires one `input`, and `change` fires when the field loses focus;
- a composition left open when focus moves on is kept (as `LineEdit` does);
- on a touch device whose keyboard (faked: Chrome on a desktop has none) shrinks the visual viewport, the focused field
  at the bottom is scrolled clear of the keyboard (`DisplayServer.virtual_keyboard_get_height()` is now implemented on
  the web, from `visualViewport`).

`--selftest` runs the first check against a plain `<input>` (which does put the composition in its value) and must fail it.

## Run

```bash
# 1. a nothreads web template and the editor, built in this checkout (nothing is installed):
source ~/emsdk/emsdk_env.sh
scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no
scons platform=linuxbsd target=editor webgpu=yes
# 2. export the project (to out/site) and run the test on a hidden display:
modules/html_ui/tests/web_ime/export.sh
cd modules/html_ui/tests/web_ime && xvfb-run -a node run_tests.mjs --out /tmp/web-ime-shots
```

Playwright is found the way the other web tiers find it (`webgpu_tests/lib/launch.mjs`). Exit codes: 0 pass, 1 fail,
2 no export.

`out/` is git-ignored.
