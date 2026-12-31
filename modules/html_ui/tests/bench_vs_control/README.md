# Control vs HtmlView benchmark

The same nine screens built twice, once from `Control` nodes styled by a `Theme` (`project/screens/*.gd`, `build_control`)
and once from HTML and CSS in an `HtmlView` (`build_html`), with the same palette, text sizes and rectangles, measured side
by side in one process. `project/bench.gd` is the harness, `run.py` (through `run.sh`) the runner.

| screen | what it does per frame |
| --- | --- |
| `main_menu` | nothing (title, six buttons, two panels): the idle cost |
| `hud` | rewrites about 15 values: three bars, score, timer, ammo, fps, status counters, quest and chat lines |
| `inventory` | 500 slots (border by rarity, icon, count); five counts change and the highlight moves |
| `list` | 5,000 rows in a 1000x940 scroll area (rank, name, score); one mouse wheel notch per frame |
| `settings` | about 45 widgets (sliders, check boxes, drop-downs, text fields, key buttons); three sliders move |
| `transitions` | 60 cards that move, shrink, fade and change colour every 0.7 s: CSS transitions against one parallel `Tween`. Both sides fade each card as a group: CSS `opacity` composites the card (box, border, text) as one picture and then fades it, so each Control card is a `CanvasGroup` (positioned at the card's centre, so scaling it scales about the centre like `transform`) whose `self_modulate` is tweened (its `modulate` would also fade every node inside the group). Fading every node with its own `modulate` draws a different picture (each part blended on its own) and is cheaper, so it is not what this compares |
| `tooltips` | 300 cells and a pointer that moves one cell per frame: `:hover .tip { display: block }` against `mouse_entered`/`mouse_exited` signals driving one shared tooltip panel |
| `dialogue` | a dialogue box on a HUD of 300 static chips: a typewriter line that types itself (a new line every 240 frames), four choices numbered by CSS counters, an input prompt and a glow that blends: `-godot-typewriter`, `counter()`, `<godot-input>` and `mix-blend-mode: screen` against a Label's `visible_characters`, written numbers, a Label and an additive `CanvasItemMaterial` (task 627: the page features the first seven screens leave out) |
| `deep_nesting` | 40 panels one inside the other and a six-level row, card, row menu; the innermost value changes every frame with its width, so the change climbs out of the nest (task 627) |

## Many views at once

`-- --mode=views --impl=html|control` (web: `?mode=views&impl=html`) runs `project/views.gd` instead of the screens: 0, 1,
10, 50 and 200 copies of one small card, each an `HtmlView` of its own or a `Control` tree, idle, with one card rewritten
per frame and with all of them rewritten. It reports the update time of each count, and `per_view` (the largest count
less the empty scene, divided by the count). One process measures one implementation, so a `bq` job takes `control` and
`html` as its two variants. `--counts=`, `--frames=` and `--warmup=` change the run; `rss_kb` and `malloc_kb` are only meaningful with one
count besides 0 in the process.

A release export skips a call to a method that does not exist without a word, so before measuring, `views.gd` updates one card
twice and reads it back: unless both the text and the bar width change, it prints `BENCH_FAILED` and no result. A native run
through `run.sh` (the screens) also fails on any `SCRIPT ERROR` in its log.

## Running it

```bash
pb proc gpu-preflight                              # the card must be free; a scons build on the box makes timings noisy
modules/html_ui/tests/bench_vs_control/run.sh      # native, Forward+, Vulkan on the real GPU, hidden Xvfb display
run.sh --renderer mobile                           # or gl_compatibility
run.sh --only hud,list --runs 3 --out <dir>        # a subset; --runs pools several processes
run.sh --shots <dir>                               # also one PNG per screen and version, to compare by eye
run.sh --web                                       # a web export in headed system Chrome on the real GPU
run.sh --check                                     # exit 1 when HtmlView regressed against baseline.json
run.sh --update-baseline                           # store this run as the baseline for this platform and renderer
```

**Timing through the build queue** (`pb proc media-bench`, task 627): `bq_job.sh <editor before> <editor after> <out dir> [screens] [task]` copies
each editor binary beside the imported project and writes `<out dir>/job.json`, a bench job of the HtmlView side of the screens named (default
`dialogue,deep_nesting`, the two for what the other seven cannot see), the number being the geometric mean of `frame.update_ms`. Then
`bq submit <out dir>/job.json --project godotwebgpu --task <id>` and `bq wait <id>` in the background. The queue picks the media server
(a GTX 1080) and holds its clocks; `run.sh --check` itself needs the card and a quiet machine, so CI does not run it (the work counts of the
same features are in the unit tests: `[HtmlUI][Scale][Guard]`).

It needs `bin/godot.linuxbsd.editor.x86_64` (`EDITOR_BIN`) and, for `--web`, a nothreads release web template
(`TEMPLATE_ZIP`, default `bin/godot.web.template_release.wasm32.nothreads.zip`), built in the tree and never installed:

```bash
source ~/emsdk/emsdk_env.sh
scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no linker=mold -j4
```

The project is copied to a scratch folder (`SCRATCH`, default a fresh `/tmp` one), imported, run, and the results written to
`results.json` and `results.md` in `--out` (default the scratch folder). The native window is a quarter of the 1920x1080
viewport (stretch mode `viewport`): every frame is copied to Xvfb, which costs about 70 ms at full size, so a full-size window
would idle the card at low clocks (the `gpu-under-xvfb` procedure). Even so the frame time sits near 12 ms, which is what a
present to Xvfb costs: **read the CPU and GPU rows, not the frame time, to compare the two** (the frame time still shows
hitches: p99 and the 1% low). The web run uses Chrome's own compositor, so there the frame time is real.

The project takes `--ballast=N` after `--` (not a `run.py` option; 7000 is about 9 ms on the 4080): every second frame it draws a
second 1920x1080 viewport whose shader loops N times a pixel. A UI alone leaves the card at low clocks (250 to 900 MHz), where the GPU
times are several times too high and the ratio of the two sides moves from one session to the next; with ballast the card is clocked as a
game has it. The end of the ballast's work falls into the measured viewport's time (about 0.2 ms, ten times the UI), so `render_gpu_ms`
then counts only the frames without it; both phases are in the results as `gpu_phase_0` and `gpu_phase_1`. Log
`nvidia-smi --query-gpu=clocks.gr,clocks.mem` beside any GPU ratio. On 2026-12-19, at 2,640 MHz (3 processes, HtmlView against Control):
transitions 0.056 against 0.057 ms (0.96), settings 0.021 against 0.020 (1.05), HUD 0.017 against 0.014 (1.14).

Each screen is built `--rounds` times per side (the order flips every round, so a machine that drifts hits both alike), after
`--warmup` frames each `--frames` frames are recorded, then `--clicks` scripted clicks. A cell of the table is the median of the
round medians, and `(a-b)` is the range of those. The box is shared: `results.md` records the load average and the number of
scons processes before and after, and a number to quote needs an idle box and `--runs 3`.

`--check` compares HtmlView with `baseline.json` (one entry per platform and renderer): timings as the ratio HtmlView/Control
(which cancels how fast the machine is just now, `--tolerance`, default 30%), canvas draw calls and items as they are
(`--count-tolerance`, 5%), memory with 25% and 2 MiB of slack. Timings under 0.05 ms are ignored. Run `--update-baseline`
after an intended change, in the same commit.

## What the metrics mean

| metric | meaning |
| --- | --- |
| load: build code | the time the screen's own build function takes (creating nodes, or parsing the HTML into the DOM) |
| load: first frame ready to draw | from the start of the build to `RenderingServer.frame_pre_draw` of the first frame: build, style, layout, display list, canvas items; no present |
| load: first frame presented | the same to `frame_post_draw` (includes the present) |
| frame time | between the starts of two frames, median, p99 and the "1% low" (the mean of the slowest 1% of frames) |
| CPU: update before draw | from after the harness's own per-frame reads (below) to `frame_pre_draw`: input, scripts, containers or HtmlView style, layout and paint recording, canvas item updates: the main thread's work before it draws. No HtmlView statistics are read in these frames (see below) |
| CPU: of which the screen's script | the per-frame code in `step()` (setting texts and widths, sending input); it runs inside the line above |
| CPU: render | the viewport's measured render CPU time (`viewport_get_measured_render_time_cpu`) |
| GPU: render | the viewport's measured GPU time. Under Xvfb the card runs at low clocks, so the absolute numbers are several times too high; compare the sides only |
| HtmlView: sheets and environment, style, layout, display list, canvas items | `HtmlView.get_update_stats()`; a frame without an update counts 0 (`get_paint_stats().updates` says whether one ran). Read in a quarter as many frames after the timed ones: read in the timed frames they made the next update of the main menu 17 us slower, which only the HtmlView side paid (results from before 31 December 2026 carry that) |
| canvas draw calls, objects | the viewport's canvas draw calls and drawn objects per frame |
| canvas items alive | Control: visible CanvasItem nodes; HtmlView: items of the retained paint tree (`get_paint_stats().items`) |
| nodes, HTML elements | engine nodes added by the build; DOM elements |
| memory: heap (malloc) | `HtmlView._get_malloc_memory_usage()` after the build, minus before: `uordblks + hblkhd` from glibc `mallinfo2()` on Linux (both arena and mmap-backed allocations). Covers Godot's allocator and plain `malloc` inside third-party libraries (HarfBuzz, ICU, FreeType, lexbor) alike for both Control and HtmlView, so it does not undercount Control's text stack the way `MEMORY_STATIC` does. Unavailable in web exports and on non-glibc platforms (shown as `n/a`, with a note in `results.md`). Process resident figures (`RssAnon` and the like) cannot stand in for it because glibc retains freed pages across rounds |
| memory: static (Godot only) | `MEMORY_STATIC` (debug and editor builds only; shown as `n/a` in a release web template) after the build, minus before. Kept alongside the heap row for continuity with earlier runs; it counts only what goes through `Memory::alloc_static`, so it misses what third-party libraries take with plain `malloc` (HarfBuzz, ICU, FreeType) and flatters the Control side |
| memory: video | `RENDERING_INFO_VIDEO_MEM_USED` after the build, minus before. Every memory row has what the screen before gave back in it: a few hundred KiB of noise, sometimes negative |
| click: handler | from injecting a press and a release at the target to the screen's handler running |
| click: change drawn | to the end of the frame that draws the change |

The click rows read `n/a` for a version of a screen with no click target (the Control side of `dialogue` and `deep_nesting`): no
clicks are sent to it (`has_click_target()` in `screens/base.gd`).

Input is pushed into the viewport in local coordinates, the same for both sides. The Control side scripts what a developer
would: `Tween`, signals and one shared tooltip panel, `ScrollContainer`, `GridContainer`, `VBoxContainer`. The HtmlView side
uses the DOM API the same way (`text_content`, `set_style`, `add_class`) and CSS for what CSS does (transitions, `:hover`).
One caveat on the list: a mouse wheel notch scrolls the Control side further than the HtmlView side, so the rows moving
through differ; every frame still scrolls and both draw about 36 rows.

Effects are drawn alike on both sides. The inventory's 30 locked slots fade with `opacity: 0.4` on the HtmlView side, a group
fade of the slot and what is in it; on the Control side the slot Panel sits in a `CanvasGroup` faded through its `self_modulate`
(inside a plain Control, since a `GridContainer` lays out only Controls). A group is faded through `self_modulate`, never
`modulate`, which Godot also passes down to every node inside the group. Rounded boxes, borders, clips and hover colours match
without any of this.

## Current results

Native, Forward+, Vulkan on the RTX 4080 SUPER under Xvfb (the `gpu-under-xvfb` procedure; `gpu-preflight` passed its adapter
and VRAM checks but not the "no heavy process" one, because other workers' scons builds were running all the time: load
average 7 to 25 on 24 CPUs, so quote the shape, not the digits). This is the engine with the task 199 changes (below). The
first run, before them, is kept in "What changed" for the A/B. Regenerate with `run.sh --out <dir>`.

Engine 4.8-stable (custom_build), Linux, native, renderer forward_plus (vulkan), adapter NVIDIA GeForce RTX 4080 SUPER.
Viewport 1920x1080, window 960x540; 240 frames after 40 warm-up, 3 rounds per side (order alternating), 1 process run(s), 20 clicks.
Machine load (shared: other builds may run): 1-minute load average 23.48 before, 7.32 after, on 24 CPUs; scons processes running: 3 before, 2 after.

Each cell is the median over the rounds; (a-b) is the range of the round medians. Ratio is HtmlView / Control, so below 1 means HtmlView is cheaper.

### HUD (about 15 values rewritten per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 2.121 (1.600-2.229) | 0.550 (0.529-0.578) | 0.26 |
| load: until the first frame is ready to draw (ms) | 2.993 (2.285-6.644) | 12.0 (11.0-15.8) | 4.02 |
| load: until the first frame is presented (ms) | 13.9 (13.3-21.6) | 24.6 (24.3-29.6) | 1.76 |
| frame time, median (ms) | 11.8 (11.7-12.2) | 13.0 (12.3-13.9) | 1.10 |
| frame time, p99 (ms) | 13.6 | 19.8 | 1.45 |
| frame time, 1% low (ms, mean of the slowest 1%) | 14.2 | 24.9 | 1.76 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.333 (0.269-0.408) | 0.757 (0.693-0.827) | 2.27 |
| CPU: of which the screen's own script (ms) | 0.043 (0.032-0.058) | 0.067 (0.060-0.072) | 1.56 |
| CPU: render, viewport measure (ms) | 0.055 (0.043-0.073) | 0.066 (0.059-0.067) | 1.20 |
| GPU: render, viewport measure (ms) | 0.060 (0.015-0.117) | 0.664 (0.134-1.080) | 11.07 |
| HtmlView: sheets and environment (ms) | - | 0.009 (0.001-0.002) |  |
| HtmlView: style (ms) | - | 0.088 (0.078-0.092) |  |
| HtmlView: layout (ms) | - | 0.341 (0.309-0.376) |  |
| HtmlView: display list (ms) | - | 0.036 (0.032-0.041) |  |
| HtmlView: canvas items (ms) | - | 0.101 (0.090-0.115) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 40 | 35 | 0.88 |
| canvas objects drawn per frame | 290 | 293 | 1.01 |
| canvas items alive | 54 | 10 (10-11) | 0.19 |
| nodes (engine) added | 53 | 1 | 0.02 |
| HTML elements | - | 47 |  |
| memory: static, added (KiB) | 677 (677-678) | 864 (-2,029-864) | 1.28 |
| memory: video, added (KiB) | 213 | 16 (-368-16) | 0.08 |
| click: until the handler ran (ms) | 0.045 (0.042-0.054) | 0.203 (0.202-0.216) | 4.51 |
| click: until the change was drawn (ms) | 11.5 (11.1-12.6) | 12.0 (11.5-12.3) | 1.04 |

### Inventory grid (500 slots, 5 counts and the highlight change per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 26.6 (25.9-27.2) | 5.367 (4.666-8.477) | 0.20 |
| load: until the first frame is ready to draw (ms) | 41.2 (41.0-41.4) | 27.4 (23.9-35.7) | 0.67 |
| load: until the first frame is presented (ms) | 54.5 (53.4-54.7) | 41.2 (37.4-49.1) | 0.76 |
| frame time, median (ms) | 13.8 (13.5-13.8) | 15.5 (15.3-16.6) | 1.12 |
| frame time, p99 (ms) | 15.8 | 20.9 | 1.33 |
| frame time, 1% low (ms, mean of the slowest 1%) | 16.2 | 27.3 | 1.68 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.338 (0.329-0.343) | 2.010 (1.916-2.384) | 5.95 |
| CPU: of which the screen's own script (ms) | 0.044 (0.043-0.044) | 0.026 (0.025-0.029) | 0.59 |
| CPU: render, viewport measure (ms) | 0.882 (0.847-0.895) | 0.249 (0.248-0.266) | 0.28 |
| GPU: render, viewport measure (ms) | 0.515 (0.418-0.516) | 1.481 | 2.88 |
| HtmlView: sheets and environment (ms) | - | 0.013 |  |
| HtmlView: style (ms) | - | 0.083 (0.081-0.093) |  |
| HtmlView: layout (ms) | - | 0.950 (0.857-1.087) |  |
| HtmlView: display list (ms) | - | 0.522 (0.490-0.616) |  |
| HtmlView: canvas items (ms) | - | 0.336 (0.327-0.406) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 1,502 | 1,001 | 0.67 |
| canvas objects drawn per frame | 1,982 | 1,982 | 1.00 |
| canvas items alive | 1,504 | 93 (93-104) | 0.06 |
| nodes (engine) added | 1,503 | 1 | 0.00 |
| HTML elements | - | 1,505 |  |
| memory: static, added (KiB) | 15,440 | 10,627 (7,025-10,664) | 0.69 |
| memory: video, added (KiB) | 6,953 | 512 (-512-512) | 0.07 |
| click: until the handler ran (ms) | 0.644 (0.639-0.674) | 0.718 (0.647-1.375) | 1.11 |
| click: until the change was drawn (ms) | 14.0 (13.7-14.0) | 13.8 (13.2-16.3) | 0.99 |

### Scrolling list (5,000 rows, one wheel notch per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 509.5 (501.4-651.0) | 116.3 (112.5-123.3) | 0.23 |
| load: until the first frame is ready to draw (ms) | 833.2 (816.3-965.3) | 349.5 (346.7-356.9) | 0.42 |
| load: until the first frame is presented (ms) | 848.3 (830.9-979.6) | 363.3 (360.6-371.4) | 0.43 |
| frame time, median (ms) | 39.2 (37.0-39.2) | 57.8 (54.8-58.1) | 1.47 |
| frame time, p99 (ms) | 54.9 | 76.6 | 1.39 |
| frame time, 1% low (ms, mean of the slowest 1%) | 61.9 | 91.6 | 1.48 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 24.1 (22.4-24.2) | 45.1 (41.6-45.1) | 1.87 |
| CPU: of which the screen's own script (ms) | 21.7 (20.1-21.8) | 23.0 (19.2-23.9) | 1.06 |
| CPU: render, viewport measure (ms) | 2.589 (2.511-2.611) | 0.119 (0.117-0.124) | 0.05 |
| GPU: render, viewport measure (ms) | 0.158 (0.158-0.159) | 0.996 (0.995-0.996) | 6.30 |
| HtmlView: sheets and environment (ms) | - | 0.004 |  |
| HtmlView: style (ms) | - | 0.001 |  |
| HtmlView: layout (ms) | - | 0.102 (0.101-0.111) |  |
| HtmlView: display list (ms) | - | 11.8 (11.6-11.8) |  |
| HtmlView: canvas items (ms) | - | 9.917 (8.980-10.1) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 85 | 110 (108-116) | 1.29 |
| canvas objects drawn per frame | 721 | 947 (873-989) | 1.31 |
| canvas items alive | 25,007 | 516 (515-556) | 0.02 |
| nodes (engine) added | 25,011 | 1 | 0.00 |
| HTML elements | - | 20,007 |  |
| memory: static, added (KiB) | 391,320 (391,295-391,451) | 165,224 (165,093-167,750) | 0.42 |
| memory: video, added (KiB) | 1,662 | 2,048 (2,048-2,176) | 1.23 |
| click: until the handler ran (ms) | 0.052 (0.047-0.056) | 1.343 (1.325-1.350) | 25.83 |
| click: until the change was drawn (ms) | 14.8 (14.6-15.5) | 255.3 (253.2-264.4) | 17.29 |

### Scrolling list with content-visibility: auto on the rows (HtmlView only differs)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 511.7 (505.8-925.6) | 115.9 (115.8-118.2) | 0.23 |
| load: until the first frame is ready to draw (ms) | 830.7 (821.4-1313.5) | 325.9 (325.2-326.1) | 0.39 |
| load: until the first frame is presented (ms) | 844.2 (835.0-1328.6) | 338.8 (338.5-339.1) | 0.40 |
| frame time, median (ms) | 36.7 (36.0-37.4) | 33.6 (30.9-35.9) | 0.92 |
| frame time, p99 (ms) | 42.8 | 47.2 | 1.10 |
| frame time, 1% low (ms, mean of the slowest 1%) | 45.5 | 50.5 | 1.11 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 22.5 (22.1-22.9) | 21.1 (17.7-23.4) | 0.94 |
| CPU: of which the screen's own script (ms) | 20.0 (19.8-20.4) | 18.8 (15.8-21.3) | 0.94 |
| CPU: render, viewport measure (ms) | 2.526 (2.480-2.557) | 0.099 (0.098-0.100) | 0.04 |
| GPU: render, viewport measure (ms) | 0.158 (0.158-0.160) | 0.995 (0.994-0.996) | 6.30 |
| HtmlView: sheets and environment (ms) | - | 0.003 |  |
| HtmlView: style (ms) | - | 0.001 |  |
| HtmlView: layout (ms) | - | 0.094 (0.100-0.102) |  |
| HtmlView: display list (ms) | - | 1.596 (1.438-1.575) |  |
| HtmlView: canvas items (ms) | - | 0.197 (0.191-0.195) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 85 | 73 | 0.86 |
| canvas objects drawn per frame | 721 | 629 | 0.87 |
| canvas items alive | 25,007 | 132 | 0.01 |
| nodes (engine) added | 25,011 | 1 | 0.00 |
| HTML elements | - | 20,007 |  |
| memory: static, added (KiB) | 391,392 (391,392-391,392) | 145,034 (145,034-145,034) | 0.37 |
| memory: video, added (KiB) | 1,662 | 64 | 0.04 |
| click: until the handler ran (ms) | 0.050 (0.049-0.051) | 1.328 (1.311-1.492) | 26.56 |
| click: until the change was drawn (ms) | 14.3 (13.9-14.7) | 242.7 (240.9-243.4) | 16.97 |

### Main menu (static, 6 buttons, 2 panels)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 2.406 (1.818-2.532) | 0.374 (0.370-0.406) | 0.16 |
| load: until the first frame is ready to draw (ms) | 3.415 (2.531-6.725) | 25.1 (23.3-26.0) | 7.34 |
| load: until the first frame is presented (ms) | 14.7 (13.1-17.6) | 38.3 (36.0-39.8) | 2.60 |
| frame time, median (ms) | 11.6 (11.5-11.8) | 12.3 (11.6-12.4) | 1.07 |
| frame time, p99 (ms) | 13.3 | 14.3 | 1.07 |
| frame time, 1% low (ms, mean of the slowest 1%) | 13.7 | 15.0 | 1.09 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.075 (0.073-0.077) | 0.101 (0.096-0.103) | 1.35 |
| CPU: of which the screen's own script (ms) | 0.001 | 0.001 | 1.00 |
| CPU: render, viewport measure (ms) | 0.067 (0.065-0.068) | 0.051 (0.051-0.054) | 0.76 |
| GPU: render, viewport measure (ms) | 0.080 (0.048-0.124) | 0.796 (0.082-0.797) | 9.95 |
| HtmlView: sheets and environment (ms) | - | 0.000 |  |
| HtmlView: style (ms) | - | 0.000 |  |
| HtmlView: layout (ms) | - | 0.000 |  |
| HtmlView: display list (ms) | - | 0.000 |  |
| HtmlView: canvas items (ms) | - | 0.000 |  |
| HtmlView: updates per frame | - | 0 |  |
| canvas draw calls per frame | 22 | 22 | 1.00 |
| canvas objects drawn per frame | 353 | 354 | 1.00 |
| canvas items alive | 31 | 1 (1-2) | 0.03 |
| nodes (engine) added | 30 | 1 | 0.03 |
| HTML elements | - | 30 |  |
| memory: static, added (KiB) | 584 (584-585) | 687 (686-4,525) | 1.18 |
| memory: video, added (KiB) | 111 | 16 (16-1,296) | 0.14 |
| click: until the handler ran (ms) | 0.053 (0.053-0.059) | 0.412 (0.335-0.420) | 7.77 |
| click: until the change was drawn (ms) | 11.4 (11.4-11.5) | 12.1 (11.9-12.6) | 1.06 |

### Settings form (about 45 widgets, 3 sliders move per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 5.679 (5.274-7.058) | 0.957 (0.645-0.996) | 0.17 |
| load: until the first frame is ready to draw (ms) | 7.185 (6.699-9.148) | 13.5 (13.3-15.3) | 1.88 |
| load: until the first frame is presented (ms) | 18.5 (18.2-20.9) | 26.8 (25.7-28.6) | 1.45 |
| frame time, median (ms) | 11.9 (11.5-12.2) | 12.9 (12.6-13.6) | 1.08 |
| frame time, p99 (ms) | 13.6 | 15.0 | 1.11 |
| frame time, 1% low (ms, mean of the slowest 1%) | 13.8 | 16.0 | 1.16 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.220 (0.209-0.232) | 0.478 (0.474-0.509) | 2.17 |
| CPU: of which the screen's own script (ms) | 0.022 (0.021-0.022) | 0.018 (0.018-0.019) | 0.82 |
| CPU: render, viewport measure (ms) | 0.113 (0.112-0.118) | 0.074 (0.074-0.077) | 0.65 |
| GPU: render, viewport measure (ms) | 0.162 | 0.989 (0.988-0.989) | 6.10 |
| HtmlView: sheets and environment (ms) | - | 0.011 |  |
| HtmlView: style (ms) | - | 0.002 |  |
| HtmlView: layout (ms) | - | 0.004 |  |
| HtmlView: display list (ms) | - | 0.226 (0.227-0.241) |  |
| HtmlView: canvas items (ms) | - | 0.109 (0.108-0.116) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 105 | 85 | 0.81 |
| canvas objects drawn per frame | 443 | 446 | 1.01 |
| canvas items alive | 79 | 23 | 0.29 |
| nodes (engine) added | 104 | 1 | 0.01 |
| HTML elements | - | 87 |  |
| memory: static, added (KiB) | 1,811 (1,810-2,052) | 1,188 (1,188-1,229) | 0.66 |
| memory: video, added (KiB) | 460 (460-600) | 32 | 0.07 |
| click: until the handler ran (ms) | 0.050 (0.043-0.053) | 0.215 (0.212-0.221) | 4.30 |
| click: until the change was drawn (ms) | 11.5 (11.1-12.3) | 14.0 (13.2-14.1) | 1.22 |

### Tooltip storm (300 cells, the pointer moves one cell per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 13.4 (11.8-13.7) | 2.912 (2.563-4.098) | 0.22 |
| load: until the first frame is ready to draw (ms) | 21.2 (19.1-22.0) | 14.0 (12.2-15.5) | 0.66 |
| load: until the first frame is presented (ms) | 32.5 (29.7-34.3) | 25.1 (23.5-28.7) | 0.77 |
| frame time, median (ms) | 12.2 (11.9-13.3) | 13.1 (12.8-13.6) | 1.08 |
| frame time, p99 (ms) | 14.5 | 15.3 | 1.06 |
| frame time, 1% low (ms, mean of the slowest 1%) | 14.8 | 17.7 | 1.19 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.473 (0.468-0.495) | 1.182 (1.144-1.346) | 2.50 |
| CPU: of which the screen's own script (ms) | 0.263 (0.259-0.271) | 0.113 (0.109-0.129) | 0.43 |
| CPU: render, viewport measure (ms) | 0.452 (0.442-0.498) | 0.161 (0.157-0.169) | 0.36 |
| GPU: render, viewport measure (ms) | 0.333 | 1.306 (0.423-1.307) | 3.92 |
| HtmlView: sheets and environment (ms) | - | 0.000 |  |
| HtmlView: style (ms) | - | 0.034 (0.033-0.039) |  |
| HtmlView: layout (ms) | - | 0.513 (0.433-0.531) |  |
| HtmlView: display list (ms) | - | 0.233 (0.233-0.273) |  |
| HtmlView: canvas items (ms) | - | 0.206 (0.199-0.225) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 604 | 603 | 1.00 |
| canvas objects drawn per frame | 1,424 | 1,424 | 1.00 |
| canvas items alive | 605 | 16 (16-18) | 0.03 |
| nodes (engine) added | 605 | 1 | 0.00 |
| HTML elements | - | 1,204 |  |
| memory: static, added (KiB) | 8,008 (8,007-8,008) | 6,090 (2,054-6,093) | 0.76 |
| memory: video, added (KiB) | 4,172 | -128 (-1,152--128) | -0.03 |
| click: until the handler ran (ms) | 0.243 (0.239-0.327) | 0.294 (0.287-0.301) | 1.21 |
| click: until the change was drawn (ms) | 11.2 (10.9-13.5) | 11.7 (10.7-11.8) | 1.04 |

### Transitions (60 cards, CSS transitions vs one Tween)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 3.771 (3.583-4.093) | 0.794 (0.784-1.098) | 0.21 |
| load: until the first frame is ready to draw (ms) | 5.678 (5.440-6.349) | 11.5 (10.8-13.5) | 2.03 |
| load: until the first frame is presented (ms) | 16.5 (16.4-18.0) | 24.0 (21.9-26.4) | 1.45 |
| frame time, median (ms) | 12.9 (12.7-13.8) | 13.6 (12.4-13.7) | 1.06 |
| frame time, p99 (ms) | 14.9 | 15.5 | 1.04 |
| frame time, 1% low (ms, mean of the slowest 1%) | 15.9 | 29.0 | 1.83 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 1.406 (1.403-1.475) | 0.818 (0.780-0.832) | 0.58 |
| CPU: of which the screen's own script (ms) | 0.002 | 0.002 | 1.00 |
| CPU: render, viewport measure (ms) | 0.130 (0.123-0.135) | 0.086 (0.080-0.088) | 0.66 |
| GPU: render, viewport measure (ms) | 0.158 (0.105-0.159) | 0.905 (0.096-0.968) | 5.73 |
| HtmlView: sheets and environment (ms) | - | 0.010 |  |
| HtmlView: style (ms) | - | 0.024 |  |
| HtmlView: layout (ms) | - | 0.012 |  |
| HtmlView: display list (ms) | - | 0.178 (0.202-0.211) |  |
| HtmlView: canvas items (ms) | - | 0.402 (0.317-0.339) |  |
| HtmlView: updates per frame | - | 0.8 |  |
| canvas draw calls per frame | 123 | 122 | 0.99 |
| canvas objects drawn per frame | 418 | 418 | 1.00 |
| canvas items alive | 124 | 3 (2-4) | 0.02 |
| nodes (engine) added | 123 | 1 | 0.01 |
| HTML elements | - | 65 |  |
| memory: static, added (KiB) | 1,634 (1,634-1,768) | -563 (-568-898) | -0.34 |
| memory: video, added (KiB) | 848 (848-976) | -1,120 (-1,120--96) | -1.32 |
| click: until the handler ran (ms) | 0.047 (0.045-0.047) | 0.229 (0.224-0.260) | 4.87 |
| click: until the change was drawn (ms) | 12.1 (11.5-12.1) | 12.6 (11.7-13.3) | 1.04 |

## What the first run said, and what task 199 changed

The first table (same box, same settings, the commit before the optimisations) against this one, HtmlView side, CPU ms of the
update before draw per frame:

| screen | first run | now | what did it |
| --- | ---: | ---: | --- |
| HUD (15 values per frame) | 1.42 | 0.76 | the `sheets` stage no longer asks the display server for the colour scheme and scale on every update (0.64 ms -> 0.01) |
| inventory (500 slots) | 2.69 | 2.01 | the same |
| settings form | 1.01 | 0.48 | the same |
| tooltip storm | 2.22 | 1.18 | the same |
| 5,000 row list, scrolling | 70.1 | 45.1 | a scrolled layer moves its canvas item and records nothing again (canvas items 30.7 -> 9.7 ms) |
| the same with `content-visibility: auto` on the rows | - | 21.1 | off-screen rows are not painted (display list 10.2 -> 0.84 ms, canvas items 9.7 -> 0.2 ms); the Control version needs 22.5 ms |

What was already true and still is:

- **Idle costs the same on the CPU** (main menu: 0.10 ms against 0.07 ms), and HtmlView builds screens faster in code
  (0.2 to 0.3 times the build time) but needs 10 to 28 ms to get its first frame ready (style, layout, paint of a fresh view) where a few
  hundred Controls need 2 to 7 ms. Past a thousand elements HtmlView wins the load: the 5,000 row list is ready in about 340 ms against
  830 ms, in 146 MB of static memory against 391 MB, and 520 canvas items against 25,007 nodes.
- **A small per-frame edit still costs 2 to 4 times the CPU of a Control** (HUD 0.76 ms against 0.33, inventory 2.0 against 0.34,
  settings 0.48 against 0.22, tooltips 1.2 against 0.47): style, layout and the display list run for the whole page on every
  edit (task 173 and 208 are on layout).
- **HtmlView draws with a handful of canvas items but not fewer draw calls**: the HUD takes 35 draw calls against 40 and the
  500 slot inventory 1,001 against 1,502. Its GPU time is higher everywhere, 0.7 to 1.5 ms against 0.1 to 0.5 (card at low
  clocks under Xvfb, so look at the ratio): the shader that serves every box is dearer than a plain rectangle, and even the idle
  main menu pays 0.8 ms.
- **The list's wheel handler** takes about 20 ms in both versions (the Control side is the ScrollContainer over 25,000 nodes; the
  HtmlView side starts with a forced `update_now()` that, after the previous notch, paints once more before the scroll is applied: not measured on its own) and a click that changes one text on
  the 5,000 row page takes 240 to 260 ms to draw: a full style and layout of 20,000 elements.
- **A scripted click takes 1.2 to 3 ms to reach the handler in HtmlView** against 0.04 to 0.9 ms for a Control, a constant that
  does not depend on the page.
- **Transitions**: 0.8 ms of update against 1.4 ms for the 60 card Tween. (The first run updated on only 18% of frames and read
  0.12 ms; a change that arrived with the merge of webgpu-4.8 made the animation update on 85% of them, which is what 0.6 s of
  transition in every 0.7 s should do, so the two numbers are not comparable.)

Two bugs found on the way, both outside this task's lane: a grid with 27 or more auto-placed columns crashed (fixed here, see
the git log), and an absolutely positioned box inside a positioned one (`absolute` inside `absolute` or `relative`, both with
backgrounds) paints only one of the two (paint order of positioned boxes, task 209); the screens avoid that nesting.

## The same in the web export

`run.sh --web`: the nothreads release template of this tree in headed system Chrome 159 on the RTX 4080 SUPER (WebGPU, Forward+;
2 rounds, 150 frames), under Xvfb and a load average of 7 to 18. The shape is the native one: per-frame edits cost HtmlView
about 2 to 4 times a Control's CPU, the 5,000 row list needs `content-visibility: auto` to scroll as fast as the Control
version (frame time 26 ms against 57 ms without), its first frame is ready in about half the time, and the HtmlView screens use a tenth of the
canvas items. Memory is not tracked in a release template (n/a). Here the frame time is a real one (the browser composites); the
Tween screen is the slow one on the Control side (69 ms a frame for 60 cards with group opacity).

Engine 4.8-stable (custom_build), Web, web (Chrome), renderer forward_plus (webgpu), adapter WebGPU Device.
Viewport 1920x1080, window 960x540; 150 frames after 40 warm-up, 2 rounds per side (order alternating), 1 process run(s), 20 clicks.
Machine load (shared: other builds may run): 1-minute load average 6.79 before, 18.44 after, on 24 CPUs; scons processes running: 2 before, 2 after.

Each cell is the median over the rounds; (a-b) is the range of the round medians. Ratio is HtmlView / Control, so below 1 means HtmlView is cheaper.

#### HUD (about 15 values rewritten per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 2.210 (1.840-2.210) | 0.820 (0.715-0.820) | 0.37 |
| load: until the first frame is ready to draw (ms) | 3.325 (2.825-3.325) | 6.060 (4.215-6.060) | 1.82 |
| load: until the first frame is presented (ms) | 3.750 (3.055-3.750) | 7.345 (4.825-7.345) | 1.96 |
| frame time, median (ms) | 24.3 (20.6-24.3) | 26.6 (22.1-26.6) | 1.09 |
| frame time, p99 (ms) | 29.1 | 35.2 | 1.21 |
| frame time, 1% low (ms, mean of the slowest 1%) | 29.1 | 40.2 | 1.38 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.715 (0.425-0.715) | 1.310 (1.020-1.310) | 1.83 |
| CPU: of which the screen's own script (ms) | 0.100 (0.060-0.100) | 0.135 (0.115-0.135) | 1.35 |
| CPU: render, viewport measure (ms) | 0.165 (0.100-0.165) | 0.175 (0.130-0.175) | 1.06 |
| GPU: render, viewport measure (ms) | 0.124 | 1.141 (1.140-1.141) | 9.20 |
| HtmlView: sheets and environment (ms) | - | 0.003 (0.000-0.005) |  |
| HtmlView: style (ms) | - | 0.207 (0.140-0.185) |  |
| HtmlView: layout (ms) | - | 0.671 (0.470-0.610) |  |
| HtmlView: display list (ms) | - | 0.059 (0.035-0.045) |  |
| HtmlView: canvas items (ms) | - | 0.178 (0.140-0.170) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 40 | 35 | 0.88 |
| canvas objects drawn per frame | 290 | 292 | 1.01 |
| canvas items alive | 54 | 10 | 0.19 |
| nodes (engine) added | 53 | 1 | 0.02 |
| HTML elements | - | 47 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.095 (0.055-0.095) | 0.485 (0.390-0.485) | 5.11 |
| click: until the change was drawn (ms) | 0.890 (0.520-0.890) | 2.120 (1.380-2.120) | 2.38 |

#### Inventory grid (500 slots, 5 counts and the highlight change per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 33.5 (31.2-33.5) | 5.410 (4.720-5.410) | 0.16 |
| load: until the first frame is ready to draw (ms) | 50.7 (48.4-50.7) | 22.1 (21.3-22.1) | 0.44 |
| load: until the first frame is presented (ms) | 53.4 (51.9-53.4) | 23.7 (22.8-23.7) | 0.44 |
| frame time, median (ms) | 26.3 (23.9-26.3) | 22.3 (19.6-22.3) | 0.85 |
| frame time, p99 (ms) | 37.5 | 29.5 | 0.79 |
| frame time, 1% low (ms, mean of the slowest 1%) | 39.1 | 30.1 | 0.77 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.405 (0.390-0.405) | 1.935 (1.820-1.935) | 4.78 |
| CPU: of which the screen's own script (ms) | 0.050 | 0.030 | 0.60 |
| CPU: render, viewport measure (ms) | 1.145 (1.125-1.145) | 0.400 (0.390-0.400) | 0.35 |
| GPU: render, viewport measure (ms) | 0.525 (0.142-0.525) | 2.413 (0.164-2.413) | 4.60 |
| HtmlView: sheets and environment (ms) | - | 0.002 |  |
| HtmlView: style (ms) | - | 0.087 (0.080-0.090) |  |
| HtmlView: layout (ms) | - | 0.929 (0.790-0.880) |  |
| HtmlView: display list (ms) | - | 0.539 (0.520-0.540) |  |
| HtmlView: canvas items (ms) | - | 0.306 (0.300-0.310) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 1,502 | 1,001 | 0.67 |
| canvas objects drawn per frame | 1,982 | 1,982 | 1.00 |
| canvas items alive | 1,504 | 100 | 0.07 |
| nodes (engine) added | 1,503 | 1 | 0.00 |
| HTML elements | - | 1,505 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.610 (0.595-0.610) | 0.915 (0.730-0.915) | 1.50 |
| click: until the change was drawn (ms) | 3.790 (3.645-3.790) | 2.270 (1.740-2.270) | 0.60 |

#### Scrolling list (5,000 rows, one wheel notch per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 664.8 (606.4-664.8) | 153.2 (106.3-153.2) | 0.23 |
| load: until the first frame is ready to draw (ms) | 1171.5 (1055.7-1171.5) | 557.9 (320.2-557.9) | 0.48 |
| load: until the first frame is presented (ms) | 1174.6 (1058.7-1174.6) | 564.1 (324.1-564.1) | 0.48 |
| frame time, median (ms) | 24.6 (22.6-24.6) | 56.9 (53.5-56.9) | 2.31 |
| frame time, p99 (ms) | 31.7 | 87.3 | 2.76 |
| frame time, 1% low (ms, mean of the slowest 1%) | 32.1 | 89.0 | 2.77 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 17.5 (15.9-17.5) | 55.0 (51.6-55.0) | 3.14 |
| CPU: of which the screen's own script (ms) | 15.2 (13.7-15.2) | 31.2 (28.1-31.2) | 2.05 |
| CPU: render, viewport measure (ms) | 2.365 (2.245-2.365) | 0.225 (0.220-0.225) | 0.10 |
| GPU: render, viewport measure (ms) | 0.164 (0.116-0.164) | 1.067 (1.065-1.067) | 6.51 |
| HtmlView: sheets and environment (ms) | - | 0.002 |  |
| HtmlView: style (ms) | - | 0.002 |  |
| HtmlView: layout (ms) | - | 0.100 (0.090-0.095) |  |
| HtmlView: display list (ms) | - | 15.0 (13.6-13.9) |  |
| HtmlView: canvas items (ms) | - | 10.5 (9.460-9.875) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 85 | 119 | 1.40 |
| canvas objects drawn per frame | 722 | 973 | 1.35 |
| canvas items alive | 25,007 | 529 | 0.02 |
| nodes (engine) added | 25,011 | 1 | 0.00 |
| HTML elements | - | 20,007 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.085 (0.065-0.085) | 2.110 (1.795-2.110) | 24.82 |
| click: until the change was drawn (ms) | 3.875 (3.075-3.875) | 368.3 (217.5-368.3) | 95.06 |

#### Scrolling list with content-visibility: auto on the rows (HtmlView only differs)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 641.0 (638.3-641.0) | 140.4 (108.0-140.4) | 0.22 |
| load: until the first frame is ready to draw (ms) | 1103.7 (1092.8-1103.7) | 454.8 (292.7-454.8) | 0.41 |
| load: until the first frame is presented (ms) | 1106.8 (1096.0-1106.8) | 455.8 (293.4-455.8) | 0.41 |
| frame time, median (ms) | 25.9 (23.3-25.9) | 26.2 (24.9-26.2) | 1.01 |
| frame time, p99 (ms) | 39.4 | 41.5 | 1.05 |
| frame time, 1% low (ms, mean of the slowest 1%) | 51.7 | 45.6 | 0.88 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 20.2 (16.8-20.2) | 25.2 (23.1-25.2) | 1.25 |
| CPU: of which the screen's own script (ms) | 17.4 (14.4-17.4) | 22.1 (20.5-22.1) | 1.27 |
| CPU: render, viewport measure (ms) | 2.550 (2.325-2.550) | 0.190 (0.180-0.190) | 0.07 |
| GPU: render, viewport measure (ms) | 0.158 (0.148-0.158) | 1.065 (0.505-1.065) | 6.74 |
| HtmlView: sheets and environment (ms) | - | 0.002 |  |
| HtmlView: style (ms) | - | 0.002 |  |
| HtmlView: layout (ms) | - | 0.087 (0.075-0.085) |  |
| HtmlView: display list (ms) | - | 2.658 (2.320-2.585) |  |
| HtmlView: canvas items (ms) | - | 0.236 (0.220-0.230) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 85 | 73 | 0.86 |
| canvas objects drawn per frame | 722 | 636 | 0.88 |
| canvas items alive | 25,007 | 132 | 0.01 |
| nodes (engine) added | 25,011 | 1 | 0.00 |
| HTML elements | - | 20,007 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.090 (0.065-0.090) | 2.150 (1.890-2.150) | 23.89 |
| click: until the change was drawn (ms) | 4.720 (2.990-4.720) | 334.9 (201.1-334.9) | 70.95 |

#### Main menu (static, 6 buttons, 2 panels)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 2.305 (1.955-2.305) | 0.355 (0.330-0.355) | 0.15 |
| load: until the first frame is ready to draw (ms) | 6.945 (2.700-6.945) | 30.5 (28.1-30.5) | 4.39 |
| load: until the first frame is presented (ms) | 7.285 (2.995-7.285) | 32.6 (30.4-32.6) | 4.48 |
| frame time, median (ms) | 21.3 (20.5-21.3) | 21.1 (20.4-21.1) | 0.99 |
| frame time, p99 (ms) | 25.4 | 31.4 | 1.23 |
| frame time, 1% low (ms, mean of the slowest 1%) | 26.9 | 40.9 | 1.52 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.070 (0.065-0.070) | 0.095 (0.090-0.095) | 1.36 |
| CPU: of which the screen's own script (ms) | 0.000 | 0.000 | 1.00 |
| CPU: render, viewport measure (ms) | 0.145 (0.125-0.145) | 0.105 (0.100-0.105) | 0.72 |
| GPU: render, viewport measure (ms) | 0.130 | 0.854 | 6.57 |
| HtmlView: sheets and environment (ms) | - | 0.000 |  |
| HtmlView: style (ms) | - | 0.000 |  |
| HtmlView: layout (ms) | - | 0.000 |  |
| HtmlView: display list (ms) | - | 0.000 |  |
| HtmlView: canvas items (ms) | - | 0.000 |  |
| HtmlView: updates per frame | - | 0 |  |
| canvas draw calls per frame | 22 | 22 | 1.00 |
| canvas objects drawn per frame | 353 | 353 | 1.00 |
| canvas items alive | 31 | 3 | 0.10 |
| nodes (engine) added | 30 | 1 | 0.03 |
| HTML elements | - | 30 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.105 (0.095-0.105) | 0.505 (0.430-0.505) | 4.81 |
| click: until the change was drawn (ms) | 0.790 (0.705-0.790) | 1.290 (1.110-1.290) | 1.63 |

#### Settings form (about 45 widgets, 3 sliders move per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 12.4 (6.595-12.4) | 0.735 (0.670-0.735) | 0.06 |
| load: until the first frame is ready to draw (ms) | 14.7 (8.755-14.7) | 4.485 (4.445-4.485) | 0.31 |
| load: until the first frame is presented (ms) | 15.5 (9.175-15.5) | 5.045 (5.025-5.045) | 0.33 |
| frame time, median (ms) | 26.7 (24.5-26.7) | 24.2 (22.4-24.2) | 0.91 |
| frame time, p99 (ms) | 43.9 | 35.0 | 0.80 |
| frame time, 1% low (ms, mean of the slowest 1%) | 47.2 | 38.5 | 0.82 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.345 (0.240-0.345) | 0.460 (0.410-0.460) | 1.33 |
| CPU: of which the screen's own script (ms) | 0.035 (0.025-0.035) | 0.030 | 0.86 |
| CPU: render, viewport measure (ms) | 0.235 (0.160-0.235) | 0.165 (0.125-0.165) | 0.70 |
| GPU: render, viewport measure (ms) | 0.169 | 1.073 | 6.35 |
| HtmlView: sheets and environment (ms) | - | 0.002 |  |
| HtmlView: style (ms) | - | 0.004 (0.000-0.005) |  |
| HtmlView: layout (ms) | - | 0.009 |  |
| HtmlView: display list (ms) | - | 0.169 (0.150-0.170) |  |
| HtmlView: canvas items (ms) | - | 0.141 (0.125-0.140) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 105 | 76 | 0.72 |
| canvas objects drawn per frame | 443 | 445 | 1.00 |
| canvas items alive | 79 | 21 | 0.27 |
| nodes (engine) added | 104 | 1 | 0.01 |
| HTML elements | - | 87 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.090 (0.070-0.090) | 0.375 (0.335-0.375) | 4.17 |
| click: until the change was drawn (ms) | 1.100 (0.800-1.100) | 2.430 (2.150-2.430) | 2.21 |

#### Tooltip storm (300 cells, the pointer moves one cell per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 24.9 (23.1-24.9) | 3.425 (3.235-3.425) | 0.14 |
| load: until the first frame is ready to draw (ms) | 42.6 (40.4-42.6) | 13.4 (13.1-13.4) | 0.32 |
| load: until the first frame is presented (ms) | 45.3 (42.6-45.3) | 14.7 (14.6-14.7) | 0.32 |
| frame time, median (ms) | 29.5 (25.8-29.5) | 24.7 (24.0-24.7) | 0.84 |
| frame time, p99 (ms) | 54.3 | 43.7 | 0.81 |
| frame time, 1% low (ms, mean of the slowest 1%) | 58.2 | 45.4 | 0.78 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.760 (0.685-0.760) | 1.535 | 2.02 |
| CPU: of which the screen's own script (ms) | 0.470 (0.410-0.470) | 0.215 | 0.46 |
| CPU: render, viewport measure (ms) | 0.820 (0.780-0.820) | 0.460 (0.455-0.460) | 0.56 |
| GPU: render, viewport measure (ms) | 0.084 | 0.146 | 1.74 |
| HtmlView: sheets and environment (ms) | - | 0.001 |  |
| HtmlView: style (ms) | - | 0.068 |  |
| HtmlView: layout (ms) | - | 0.738 (0.630-0.640) |  |
| HtmlView: display list (ms) | - | 0.216 (0.200-0.205) |  |
| HtmlView: canvas items (ms) | - | 0.309 (0.285-0.290) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 604 | 603 | 1.00 |
| canvas objects drawn per frame | 1,423 | 1,424 | 1.00 |
| canvas items alive | 605 | 14 | 0.02 |
| nodes (engine) added | 605 | 1 | 0.00 |
| HTML elements | - | 1,204 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.350 (0.300-0.350) | 0.520 (0.500-0.520) | 1.49 |
| click: until the change was drawn (ms) | 2.850 (2.645-2.850) | 2.040 (2.020-2.040) | 0.72 |

#### Transitions (60 cards, CSS transitions vs one Tween)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 5.665 (3.870-5.665) | 3.020 (0.860-3.020) | 0.53 |
| load: until the first frame is ready to draw (ms) | 9.385 (6.040-9.385) | 13.3 (5.535-13.3) | 1.41 |
| load: until the first frame is presented (ms) | 10.6 (6.420-10.6) | 16.5 (6.390-16.5) | 1.55 |
| frame time, median (ms) | 69.1 (66.4-69.1) | 26.9 (22.2-26.9) | 0.39 |
| frame time, p99 (ms) | 149.3 | 34.1 | 0.23 |
| frame time, 1% low (ms, mean of the slowest 1%) | 161.2 | 34.2 | 0.21 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 2.620 (2.265-2.620) | 1.120 (0.680-1.120) | 0.43 |
| CPU: of which the screen's own script (ms) | 0.005 | 0.005 | 1.00 |
| CPU: render, viewport measure (ms) | 0.255 (0.215-0.255) | 0.230 (0.125-0.230) | 0.90 |
| GPU: render, viewport measure (ms) | 0.162 (0.161-0.162) | 1.016 | 6.27 |
| HtmlView: sheets and environment (ms) | - | 0.003 |  |
| HtmlView: style (ms) | - | 0.086 (0.000-0.005) |  |
| HtmlView: layout (ms) | - | 0.036 |  |
| HtmlView: display list (ms) | - | 0.130 (0.080-0.130) |  |
| HtmlView: canvas items (ms) | - | 0.519 (0.295-0.500) |  |
| HtmlView: updates per frame | - | 0.9 |  |
| canvas draw calls per frame | 123 | 122 | 0.99 |
| canvas objects drawn per frame | 418 | 418 | 1.00 |
| canvas items alive | 124 | 5 | 0.04 |
| nodes (engine) added | 123 | 1 | 0.01 |
| HTML elements | - | 65 |  |
| memory: static, added (KiB) | 0 | 0 | 1.00 |
| memory: video, added (KiB) | 0 | 0 | 1.00 |
| click: until the handler ran (ms) | 0.110 (0.070-0.110) | 0.430 (0.320-0.430) | 3.91 |
| click: until the change was drawn (ms) | 1.575 (1.055-1.575) | 2.365 (1.395-2.365) | 1.50 |
