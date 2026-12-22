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
- `summarize.py res <tag>` prints the medians: `_ready`, the first 12 frames after it, the longest of them, the engine's start-up
  (first long frame to `_ready`) and the milliseconds the page waited in `getShaderParameter` / `getProgramParameter` before
  `_ready` and in all (WebGL 2 exports; `webrun.mjs` keeps whole-page totals of every wrapped call and lists the status reads that
  blocked 1 ms or more as `glSlow`).
- `trace.sh <export> <name>` runs `profrun.mjs`: a V8 CPU profile of the frames after `_ready` and Chrome's
  `--trace-wasm-compilation-times` line for every function it compiled. `proftree.py prof/<name>.json HtmlView::_update_once 6 1`
  prints the call tree under a function (needs function names, see below).
- `trace_compile.py prof/<name>.log <frame>` sums the compile time and bytes per frame and class. It maps function numbers to names with
  `SIZES=<json>` (and `NIMP=<number of imported functions>`): `wasmsizes.py <template .wasm> sizes.json` writes `[size, name]`
  per function in index order, pass the names through `c++filt` first.

Function names: a release template is stripped. Link a non-LTO template with `linkflags="--profiling-funcs"` and without
`-Wl,-s` (a temporary `if not os.environ.get("KEEP_NAMES")` around it in the SConstruct; `debug_symbols=yes` also works but recompiles
everything with `-g`), export from it, and use that export for the traces.
