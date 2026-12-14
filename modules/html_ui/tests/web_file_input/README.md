# Web file input test

A web export of an `HtmlView` with a single and a `multiple` file input, driven in real Chrome (headed, real GPU) through Playwright's
`filechooser` event. The engine publishes what it holds to `window.__fi` (`project/main.gd`).

What it proves:

- a click on the field's button opens the browser's own chooser (`library_godot_html_ui.js` makes an `<input type=file>` and clicks it inside
  the pointer event that asked), not nothing, which is what a web export did before;
- the files chosen arrive as paths in the engine's in-memory file system (`/tmp/html_ui_files/<n>/<name>`), named as the files were, and the
  engine can read them back (`FileAccess`);
- `input` and `change` fire once each; a field without `multiple` gets a single-file chooser, one with it a multiple one.

`--selftest` loads the page with both fields `disabled`: no chooser opens, so the first check must fail.

## Run

```bash
# a nothreads web template and the editor, built in this checkout (nothing is installed):
source ~/emsdk/emsdk_env.sh
scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no
scons platform=linuxbsd target=editor webgpu=yes
modules/html_ui/tests/web_file_input/export.sh
xvfb-run -a -s "-screen 0 1280x800x24" node modules/html_ui/tests/web_file_input/run_tests.mjs [--selftest]
```
