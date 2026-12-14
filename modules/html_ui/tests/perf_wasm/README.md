# html_ui wasm timing (gate G3)

Gate G3 of the HTML + CSS UI plan (`webgpu_notes/TASKS.md` 2.92): *1,000 elements restyled and laid out in under 2 ms in a
single-threaded wasm export*. This folder measures it, inside the engine, so the number is the engine's and not the browser's.

`project/` is a small Godot project. Its `main.gd` makes an `HtmlView`, loads a game UI page (1,219 elements: HUD, a
200 slot inventory grid, 100 list rows) and a leaderboard of 2,000 `<li>` rows (10,004 elements), and for each page times,
with `Time.get_ticks_usec()` around `HtmlView.update_now()`, many repetitions (6 warm-up, 40 measured), the median of:

| row | what is timed |
| --- | --- |
| `cold` | a freshly loaded document and its stylesheet: rule index, style, layout, display list, canvas items |
| `viewport_change` | the view resized: everything is restyled and laid out again |
| `edit <id> <class>` | one class toggled on one element (a localised edit) |
| `cold, no min size`, `edit .., no min size` | the same with `content_minimum_size` off |

The columns come from `HtmlView.get_update_timings()` (stylesheets, style, layout, display list, canvas items); `other` is what
the update did after painting, which is the second layout that measures the control's minimum size (a control in a container,
or one whose `size` is set, asks for it). Switch it off with `content_minimum_size = false` when the view does not size a container.

## Running it

```bash
# Native editor (the same project runs headless), and a nothreads release web template in headed Chrome on the real GPU:
modules/html_ui/tests/perf_wasm/run.sh                # needs bin/godot.linuxbsd.editor.x86_64 and the web template
modules/html_ui/tests/perf_wasm/run.sh --native-only
```

The web template is built in the tree, never installed:

```bash
source ~/emsdk/emsdk_env.sh
scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no -j4
# -> bin/godot.web.template_release.wasm32.nothreads.zip   (TEMPLATE_ZIP=<path> to use another)
```

`run.sh` copies the project to a scratch folder, exports it with the editor under `xvfb-run`, fetches the browser harness of the
`browser-gpu` procedure with `pb proc browser-gpu --files` and runs `run_chrome.mjs`: headed system Chrome on the real GPU,
Xvfb, a throwaway profile, the adapter checked (a software adapter aborts the run). The page prints its result to
`window.PERF_RESULT`; `table.py` prints native and web side by side. Results and the exported project stay in `$SCRATCH`
(a fresh `/tmp` folder by default).

The timings are CPU work, not GPU work, so the card does not change them, but the box does: other builds on a shared machine
move a median by 30% or more. Run it twice, on an idle machine for a number to quote, and compare runs made together.
