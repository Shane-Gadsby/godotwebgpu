# HtmlView first update, download and start-up on the web

The scripts behind `webgpu_notes/TASKS.md` 4.156 (board task 535): a baked web export in real-GPU Chrome, what its first frames
cost, and which WebAssembly functions the browser compiled for them. Built for Tuckr (a game as HtmlView against the same game
as Controls) but it measures any export whose autoload calls `JavaScriptBridge.eval("window.__boot&&__boot()")` once in `_ready`
(and, for the whole-bench mode, `__mark('<phase>')` / `__done()`).

Rules (`pb proc browser-gpu`): the system Chrome, headed, under `xvfb-run`, never `--headless`; WebGPU exports get the Vulkan
flags, WebGL 2 exports add `--use-angle=vulkan`. Nothing here touches a desktop. Run on an idle machine and under its GPU lock, with
the exports interleaved: the first frames move by tens of milliseconds between rounds.

Layout of the work folder (`BENCH_BASE`, default the current folder): `exports/<name>/web/` (Godot's web export), `res/`, `prof/`,
and `npm install playwright-core` (Chrome itself is `/usr/bin/google-chrome-stable`, or `CHROME_BIN`).

- `rounds.sh <tag> <rounds> <export>...` runs `webrun.mjs` round-robin. It records page start to `_ready`, the cost of every
  `requestAnimationFrame` callback of the first frames with the slow GL or WebGPU calls inside them, and (without `EARLY=1`) the
  bench's phases. `SHOT=<png>` or `SHOTPHASE=menu,cafe SHOTDIR=<dir>` take screenshots for a before and after picture check.
- `summarize.py res <tag>` prints the medians: `_ready`, the first 12 frames after it, the longest of them.
- `trace.sh <export> <name>` runs `profrun.mjs`: a V8 CPU profile of the frames after `_ready` and Chrome's
  `--trace-wasm-compilation-times` line for every function it compiled. `proftree.py prof/<name>.json HtmlView::_update_once 6 1`
  prints the call tree under a function (needs function names, see below).
- `trace_compile.py prof/<name>.log <frame>` sums the compile time and bytes per frame and class. It maps function numbers to names with
  `SIZES=<json>` (and `NIMP=<number of imported functions>`): `wasmsizes.py <template .wasm> sizes.json` writes `[size, name]`
  per function in index order, pass the names through `c++filt` first.

Function names: a release template is stripped. Link a non-LTO template with `linkflags="--profiling-funcs"` and without
`-Wl,-s` (a temporary `if not os.environ.get("KEEP_NAMES")` around it in the SConstruct; `debug_symbols=yes` also works but recompiles
everything with `-g`), export from it, and use that export for the traces.
- `compile_kb.py <prof folder> <tag>` sums the bytes the browser compiled in the longest frame after `_ready`, from `profrun.mjs` logs (its `__boot`
  writes a `BOOTED <Date.now()>` line).

Where the first update really is (board task 790): a scene that builds its views in `_ready` updates them in the rest of that very frame (A in
`split_frames.py`), not in the first frame after it (B1, which holds the engine's first draw); a game that builds them later (Tuckr) has the update in
a frame of B2..B12. `rounds.sh` times the frames after `_ready` only. For the split by function:

- `trace_full.sh <export> <name>` (a names-kept template, `KEEP_NAMES=1 scons ... linkflags="--profiling-funcs"`, see below) writes `prof/<name>.json`
  and `.log`: `profrun_full.mjs` starts the V8 profiler at page start and names every animation frame `__frameN`.
- `split_frames.py prof/<name>-*.json` prints the median split by category (glyph raster, font load, text shaping, HTML and CSS parse, style, layout,
  display list, painter, canvas render, shader load, WebGPU, glue), and the V8 lazy compile of each window. `compile_names.py` names the
  compiled functions (needs `wasmsizes.py` output). `frames.py res <tag>` gives the unprofiled medians of A, B1 and B2..B12 from `rounds.sh` results.
- Names kept: `KEEP_NAMES=1` leaves out `-Wl,-s` (SConstruct) and `linkflags="--profiling-funcs"` keeps the name section; the template stays LTO and
  its frames equal the production template's (Tuckr 143.1 and 142.8 ms for the first 12 frames).
- Compilation hints spike (board task 792): `compile_hints.py list <min runs> <trace logs>` names the functions V8 compiled after `_ready`, `compile_hints.py inject
  <in.wasm> <list.json> <out.wasm>` writes them into a `metadata.code.compilation_priority` section before the code section. Chrome 159 reads it only with
  `--js-flags=--wasm-compilation-hints`; pass flags that hold spaces as `CHROME_EXTRA_JSON='["--js-flags=--a --b"]'` (`CHROME_EXTRA` splits on spaces, so a second V8 flag
  in it is silently dropped).

What the WebGPU frames after `_ready` ask of the browser (board task 793), counts only, no quiet machine needed:

- `webcalls.mjs <export dir> <result.json>` (under `xvfb-run -a`, any export; a names-kept one gives readable wasm stacks) wraps every
  `queue.writeBuffer`, `writeTexture`, `createBuffer`, `createTexture`, `createShaderModule`, pipeline, bind group and `submit` after `__boot()` and
  records size, frame (0 = rest of `_ready`, 1 = the first draw), time and call stack. `ALL=1` records from page start (engine start-up too) and
  heap growth (`memory.grow`) is listed as well.
- `calls_summary.py <result.json>... [--budget-kb N]` sums them per frame and kind; `--budget-kb 900` exits 1 when the first draw writes more
  than 900 KB through `queue.writeBuffer`. The Control scene (a ColorRect and a Label) wrote 1,350 KB before task 793 and 838 KB after.

What the write of the HTML UI glyph cache costs (board task 806), timing, so through the build queue on the media server:

- `write_hitch.gd` (autoload of a scratch copy of a project, one copy with `html_ui/text/glyph_cache_folder="user://html_ui_glyphs"` and
  one without), `write_hitch.mjs` (one web export, fresh profile), `write_hitch.sh <rounds>` (interleaved pairs, web and native; the job
  folder's layout is in its header) and `write_hitch_stats.py` (paired median differences with 95% intervals).
- `write_hitch_pages.gd`/`.sh`/`_stats.py`: the same for a page with many atlas pages (tasks 822 and 927: worst frame, worst browser
  task, longest IndexedDB put). `HITCH_DUMP=<dir>` on `write_hitch.mjs` saves the browser's cache files and reloads the page (a second
  visit must store nothing); `write_hitch_payload.py <dir>...` prints each cache's unpacked size and hash, to compare two builds.
