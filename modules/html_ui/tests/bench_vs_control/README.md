# Control vs HtmlView benchmark

The same seven screens built twice, once from `Control` nodes styled by a `Theme` (`project/screens/*.gd`, `build_control`)
and once from HTML and CSS in an `HtmlView` (`build_html`), with the same palette, text sizes and rectangles, measured side
by side in one process. `project/bench.gd` is the harness, `run.py` (through `run.sh`) the runner.

| screen | what it does per frame |
| --- | --- |
| `main_menu` | nothing (title, six buttons, two panels): the idle cost |
| `hud` | rewrites about 15 values: three bars, score, timer, ammo, fps, status counters, quest and chat lines |
| `inventory` | 500 slots (border by rarity, icon, count); five counts change and the highlight moves |
| `list` | 5,000 rows in a 1000x940 scroll area (rank, name, score); one mouse wheel notch per frame |
| `settings` | about 45 widgets (sliders, check boxes, drop-downs, text fields, key buttons); three sliders move |
| `transitions` | 60 cards that move, shrink, fade and change colour every 0.7 s: CSS transitions against one parallel `Tween` |
| `tooltips` | 300 cells and a pointer that moves one cell per frame: `:hover .tip { display: block }` against `mouse_entered`/`mouse_exited` signals driving one shared tooltip panel |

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
| CPU: update before draw | frame start to `frame_pre_draw`: input, scripts, containers or HtmlView style, layout and paint recording, canvas item updates: the main thread's work before it draws |
| CPU: of which the screen's script | the per-frame code in `step()` (setting texts and widths, sending input); it runs inside the line above |
| CPU: render | the viewport's measured render CPU time (`viewport_get_measured_render_time_cpu`) |
| GPU: render | the viewport's measured GPU time. Under Xvfb the card runs at low clocks, so the absolute numbers are several times too high; compare the sides only |
| HtmlView: sheets and environment, style, layout, display list, canvas items | `HtmlView.get_update_timings()`; a frame without an update counts 0 (`get_paint_stats().updates` says whether one ran) |
| canvas draw calls, objects | the viewport's canvas draw calls and drawn objects per frame |
| canvas items alive | Control: visible CanvasItem nodes; HtmlView: items of the retained paint tree (`get_paint_stats().items`) |
| nodes, HTML elements | engine nodes added by the build; DOM elements |
| memory: static, video | `MEMORY_STATIC` (debug and editor builds only; 0 in a release web template, shown as n/a) and `RENDERING_INFO_VIDEO_MEM_USED` after the build, minus before. What the screen before gave back is in it: a few hundred KiB of noise, sometimes negative |
| click: handler | from injecting a press and a release at the target to the screen's handler running |
| click: change drawn | to the end of the frame that draws the change |

Input is pushed into the viewport in local coordinates, the same for both sides. The Control side scripts what a developer
would: `Tween`, signals and one shared tooltip panel, `ScrollContainer`, `GridContainer`, `VBoxContainer`. The HtmlView side
uses the DOM API the same way (`text_content`, `set_style`, `add_class`) and CSS for what CSS does (transitions, `:hover`).
One caveat on the list: a mouse wheel notch scrolls the Control side further than the HtmlView side, so the rows moving
through differ; every frame still scrolls and both draw about 36 rows.

## Current results

Native, Forward+, Vulkan on the RTX 4080 SUPER under Xvfb (the `gpu-under-xvfb` procedure; `gpu-preflight` passed its adapter
and VRAM checks but not the "no heavy process" one, because other workers' scons builds were running all the time: load
average about 10 on 24 CPUs, so quote the shape, not the digits). Engine at the commit this folder was added, before any of
the optimisations of task 199. Regenerate with `run.sh --out <dir>`.

Engine 4.8-stable (custom_build), Linux, native, renderer forward_plus (vulkan), adapter NVIDIA GeForce RTX 4080 SUPER.
Viewport 1920x1080, window 960x540; 240 frames after 40 warm-up, 3 rounds per side (order alternating), 1 process run(s), 20 clicks.
Machine load (shared: other builds may run): 1-minute load average 10.54 before, 8.79 after, on 24 CPUs; scons processes running: 2 before, 2 after.

Each cell is the median over the rounds; (a-b) is the range of the round medians. Ratio is HtmlView / Control, so below 1 means HtmlView is cheaper.

### HUD (about 15 values rewritten per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 1.885 (1.597-3.436) | 0.534 (0.475-0.759) | 0.28 |
| load: until the first frame is ready to draw (ms) | 2.649 (2.207-4.675) | 10.4 (10.2-17.2) | 3.94 |
| load: until the first frame is presented (ms) | 13.9 (13.0-18.9) | 24.6 (23.2-33.0) | 1.77 |
| frame time, median (ms) | 12.3 (11.9-14.0) | 14.3 (14.1-15.8) | 1.17 |
| frame time, p99 (ms) | 13.9 | 21.3 | 1.53 |
| frame time, 1% low (ms, mean of the slowest 1%) | 14.0 | 35.4 | 2.52 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.392 (0.373-0.619) | 1.418 (1.329-1.885) | 3.62 |
| CPU: of which the screen's own script (ms) | 0.054 (0.052-0.079) | 0.065 (0.063-0.085) | 1.20 |
| CPU: render, viewport measure (ms) | 0.071 (0.067-0.106) | 0.068 (0.066-0.094) | 0.96 |
| GPU: render, viewport measure (ms) | 0.117 | 1.077 (1.076-1.081) | 9.21 |
| HtmlView: sheets and environment (ms) | - | 0.637 (0.586-0.823) |  |
| HtmlView: style (ms) | - | 0.088 (0.083-0.118) |  |
| HtmlView: layout (ms) | - | 0.340 (0.329-0.498) |  |
| HtmlView: display list (ms) | - | 0.035 (0.021-0.042) |  |
| HtmlView: canvas items (ms) | - | 0.102 (0.095-0.145) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 40 | 35 | 0.88 |
| canvas objects drawn per frame | 290 | 293 | 1.01 |
| canvas items alive | 54 | 10 (10-11) | 0.19 |
| nodes (engine) added | 53 | 1 | 0.02 |
| HTML elements | - | 47 |  |
| memory: static, added (KiB) | 678 (677-678) | 748 (-2,146-748) | 1.10 |
| memory: video, added (KiB) | 213 | 16 (-368-16) | 0.08 |
| click: until the handler ran (ms) | 0.045 (0.044-0.062) | 1.426 (1.276-1.655) | 31.69 |
| click: until the change was drawn (ms) | 11.6 (11.2-13.0) | 14.4 (14.4-15.8) | 1.25 |

### Inventory grid (500 slots, 5 counts and the highlight change per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 28.3 (26.1-29.5) | 4.624 (4.600-5.054) | 0.16 |
| load: until the first frame is ready to draw (ms) | 43.1 (41.5-45.6) | 24.0 (22.7-25.5) | 0.56 |
| load: until the first frame is presented (ms) | 55.9 (54.5-57.7) | 37.7 (36.1-40.2) | 0.68 |
| frame time, median (ms) | 13.5 (13.4-14.1) | 15.6 (15.6-16.2) | 1.15 |
| frame time, p99 (ms) | 16.4 | 19.5 | 1.19 |
| frame time, 1% low (ms, mean of the slowest 1%) | 17.1 | 24.1 | 1.41 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.344 (0.321-0.348) | 2.694 (2.596-2.762) | 7.83 |
| CPU: of which the screen's own script (ms) | 0.044 (0.041-0.044) | 0.025 (0.025-0.026) | 0.57 |
| CPU: render, viewport measure (ms) | 0.952 (0.854-0.955) | 0.263 (0.254-0.265) | 0.28 |
| GPU: render, viewport measure (ms) | 0.515 (0.219-0.515) | 1.481 (0.151-1.482) | 2.88 |
| HtmlView: sheets and environment (ms) | - | 0.610 (0.602-0.654) |  |
| HtmlView: style (ms) | - | 0.076 (0.073-0.076) |  |
| HtmlView: layout (ms) | - | 1.044 (0.942-0.996) |  |
| HtmlView: display list (ms) | - | 0.492 (0.453-0.486) |  |
| HtmlView: canvas items (ms) | - | 0.353 (0.333-0.351) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 1,502 | 1,001 | 0.67 |
| canvas objects drawn per frame | 1,982 | 1,982 | 1.00 |
| canvas items alive | 1,504 | 93 (93-104) | 0.06 |
| nodes (engine) added | 1,503 | 1 | 0.00 |
| HTML elements | - | 1,505 |  |
| memory: static, added (KiB) | 15,440 | 9,424 (5,822-9,461) | 0.61 |
| memory: video, added (KiB) | 6,953 | 512 (-512-512) | 0.07 |
| click: until the handler ran (ms) | 0.853 (0.620-0.876) | 1.879 (1.863-1.980) | 2.20 |
| click: until the change was drawn (ms) | 14.6 (13.1-14.6) | 15.7 (14.0-16.1) | 1.08 |

### Scrolling list (5,000 rows, one wheel notch per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 510.6 (502.9-524.5) | 117.8 (117.0-128.6) | 0.23 |
| load: until the first frame is ready to draw (ms) | 836.0 (811.3-850.4) | 341.5 (337.6-359.3) | 0.41 |
| load: until the first frame is presented (ms) | 849.7 (825.1-865.7) | 355.9 (352.4-373.4) | 0.42 |
| frame time, median (ms) | 38.9 (36.0-39.3) | 85.3 (79.2-87.9) | 2.19 |
| frame time, p99 (ms) | 47.4 | 111.7 | 2.36 |
| frame time, 1% low (ms, mean of the slowest 1%) | 49.4 | 125.9 | 2.55 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 23.8 (21.6-23.8) | 70.1 (65.0-73.6) | 2.95 |
| CPU: of which the screen's own script (ms) | 21.2 (19.2-21.5) | 28.3 (24.0-29.7) | 1.33 |
| CPU: render, viewport measure (ms) | 2.647 (2.548-2.671) | 1.129 (1.090-1.146) | 0.43 |
| GPU: render, viewport measure (ms) | 0.158 (0.154-0.159) | 0.997 | 6.31 |
| HtmlView: sheets and environment (ms) | - | 0.754 (0.658-0.742) |  |
| HtmlView: style (ms) | - | 0.001 |  |
| HtmlView: layout (ms) | - | 0.132 (0.099-0.117) |  |
| HtmlView: display list (ms) | - | 10.7 (9.463-10.5) |  |
| HtmlView: canvas items (ms) | - | 30.7 (29.9-31.9) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 85 | 106 (102-116) | 1.25 |
| canvas objects drawn per frame | 721 | 882 (838-989) | 1.22 |
| canvas items alive | 25,007 | 518 (515-523) | 0.02 |
| nodes (engine) added | 25,011 | 1 | 0.00 |
| HTML elements | - | 20,007 |  |
| memory: static, added (KiB) | 391,320 (391,294-391,451) | 145,795 (145,791-148,447) | 0.37 |
| memory: video, added (KiB) | 1,662 | 2,048 (2,048-2,176) | 1.23 |
| click: until the handler ran (ms) | 0.048 (0.047-0.051) | 3.045 (2.766-3.527) | 63.44 |
| click: until the change was drawn (ms) | 14.3 (14.0-15.4) | 257.6 (252.4-259.1) | 17.97 |

### Main menu (static, 6 buttons, 2 panels)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 1.882 (1.769-1.981) | 0.443 (0.357-0.466) | 0.24 |
| load: until the first frame is ready to draw (ms) | 2.616 (2.419-2.632) | 28.5 (25.0-40.0) | 10.88 |
| load: until the first frame is presented (ms) | 14.4 (13.2-14.8) | 42.6 (41.5-54.3) | 2.97 |
| frame time, median (ms) | 12.1 (11.3-12.6) | 12.4 (12.4-14.7) | 1.03 |
| frame time, p99 (ms) | 13.9 | 17.5 | 1.26 |
| frame time, 1% low (ms, mean of the slowest 1%) | 14.1 | 23.7 | 1.68 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.074 (0.072-0.092) | 0.104 (0.102-0.151) | 1.41 |
| CPU: of which the screen's own script (ms) | 0.001 (0.001-0.002) | 0.001 (0.001-0.002) | 1.00 |
| CPU: render, viewport measure (ms) | 0.063 (0.060-0.073) | 0.054 (0.054-0.082) | 0.86 |
| GPU: render, viewport measure (ms) | 0.122 (0.055-0.123) | 0.796 (0.621-0.796) | 6.52 |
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
| memory: static, added (KiB) | 584 (583-585) | 592 (591-4,429) | 1.01 |
| memory: video, added (KiB) | 111 | 16 (16-1,296) | 0.14 |
| click: until the handler ran (ms) | 0.060 (0.057-0.075) | 1.413 (1.299-3.267) | 23.55 |
| click: until the change was drawn (ms) | 11.8 (11.0-12.5) | 13.9 (13.8-18.7) | 1.18 |

### Settings form (about 45 widgets, 3 sliders move per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 5.380 (4.992-7.122) | 0.715 (0.673-0.733) | 0.13 |
| load: until the first frame is ready to draw (ms) | 6.997 (6.300-9.207) | 12.8 (12.6-13.2) | 1.83 |
| load: until the first frame is presented (ms) | 17.5 (16.6-20.9) | 26.4 (25.9-28.5) | 1.51 |
| frame time, median (ms) | 11.7 (11.5-12.4) | 13.4 (13.2-14.0) | 1.15 |
| frame time, p99 (ms) | 13.4 | 16.0 | 1.19 |
| frame time, 1% low (ms, mean of the slowest 1%) | 13.7 | 19.0 | 1.39 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.219 (0.216-0.241) | 1.015 (0.983-1.139) | 4.63 |
| CPU: of which the screen's own script (ms) | 0.021 (0.021-0.023) | 0.017 (0.016-0.019) | 0.81 |
| CPU: render, viewport measure (ms) | 0.115 (0.112-0.119) | 0.074 (0.072-0.077) | 0.64 |
| GPU: render, viewport measure (ms) | 0.162 (0.162-0.165) | 0.989 | 6.10 |
| HtmlView: sheets and environment (ms) | - | 0.621 (0.532-0.648) |  |
| HtmlView: style (ms) | - | 0.001 |  |
| HtmlView: layout (ms) | - | 0.005 |  |
| HtmlView: display list (ms) | - | 0.200 (0.192-0.211) |  |
| HtmlView: canvas items (ms) | - | 0.109 (0.100-0.120) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 105 | 85 | 0.81 |
| canvas objects drawn per frame | 443 | 446 | 1.01 |
| canvas items alive | 79 | 24 (23-24) | 0.30 |
| nodes (engine) added | 104 | 1 | 0.01 |
| HTML elements | - | 87 |  |
| memory: static, added (KiB) | 1,811 (1,811-2,052) | 1,013 (1,011-1,057) | 0.56 |
| memory: video, added (KiB) | 460 (460-600) | 32 | 0.07 |
| click: until the handler ran (ms) | 0.044 (0.041-0.045) | 1.552 (1.506-1.694) | 35.27 |
| click: until the change was drawn (ms) | 11.9 (11.1-12.1) | 14.6 (14.5-16.0) | 1.23 |

### Tooltip storm (300 cells, the pointer moves one cell per frame)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 12.6 (12.2-13.0) | 2.662 (2.493-2.672) | 0.21 |
| load: until the first frame is ready to draw (ms) | 20.0 (19.5-21.0) | 11.6 (10.8-11.8) | 0.58 |
| load: until the first frame is presented (ms) | 32.4 (31.8-33.0) | 24.3 (23.9-25.0) | 0.75 |
| frame time, median (ms) | 13.1 (13.0-13.2) | 15.3 (15.2-15.7) | 1.17 |
| frame time, p99 (ms) | 15.0 | 17.9 | 1.20 |
| frame time, 1% low (ms, mean of the slowest 1%) | 15.1 | 19.4 | 1.29 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 0.478 (0.475-0.499) | 2.220 (2.169-2.253) | 4.64 |
| CPU: of which the screen's own script (ms) | 0.265 (0.258-0.282) | 0.717 (0.686-0.747) | 2.71 |
| CPU: render, viewport measure (ms) | 0.471 (0.467-0.483) | 0.172 (0.168-0.174) | 0.37 |
| GPU: render, viewport measure (ms) | 0.333 | 1.309 (1.309-1.310) | 3.93 |
| HtmlView: sheets and environment (ms) | - | 0.363 (0.350-0.380) |  |
| HtmlView: style (ms) | - | 0.032 |  |
| HtmlView: layout (ms) | - | 0.508 (0.467-0.494) |  |
| HtmlView: display list (ms) | - | 0.219 (0.217-0.264) |  |
| HtmlView: canvas items (ms) | - | 0.238 (0.230-0.242) |  |
| HtmlView: updates per frame | - | 1 |  |
| canvas draw calls per frame | 604 | 603 | 1.00 |
| canvas objects drawn per frame | 1,424 | 1,424 | 1.00 |
| canvas items alive | 605 | 15 (13-16) | 0.02 |
| nodes (engine) added | 605 | 1 | 0.00 |
| HTML elements | - | 1,204 |  |
| memory: static, added (KiB) | 8,007 (8,007-8,008) | 4,903 (862-4,904) | 0.61 |
| memory: video, added (KiB) | 4,172 | -128 (-1,152--128) | -0.03 |
| click: until the handler ran (ms) | 0.280 (0.248-0.284) | 1.236 (1.079-1.377) | 4.41 |
| click: until the change was drawn (ms) | 12.4 (12.2-12.7) | 14.3 (14.3-14.9) | 1.16 |

### Transitions (60 cards, CSS transitions vs one Tween)

| metric | Control | HtmlView | ratio |
| --- | ---: | ---: | ---: |
| load: build code (ms) | 3.696 (3.512-3.735) | 0.827 (0.785-0.949) | 0.22 |
| load: until the first frame is ready to draw (ms) | 5.528 (5.095-5.697) | 11.4 (11.2-14.5) | 2.07 |
| load: until the first frame is presented (ms) | 17.5 (16.4-18.0) | 24.3 (23.5-28.6) | 1.39 |
| frame time, median (ms) | 13.3 (12.9-13.6) | 13.3 (13.1-13.7) | 1.00 |
| frame time, p99 (ms) | 15.1 | 18.3 | 1.22 |
| frame time, 1% low (ms, mean of the slowest 1%) | 15.3 | 32.9 | 2.14 |
| CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates | 1.395 (1.299-1.439) | 0.120 (0.118-0.131) | 0.09 |
| CPU: of which the screen's own script (ms) | 0.002 | 0.002 | 1.00 |
| CPU: render, viewport measure (ms) | 0.124 (0.105-0.127) | 0.116 (0.113-0.120) | 0.94 |
| GPU: render, viewport measure (ms) | 0.159 (0.158-0.160) | 0.898 (0.897-0.899) | 5.65 |
| HtmlView: sheets and environment (ms) | - | 0.127 |  |
| HtmlView: style (ms) | - | 0.020 |  |
| HtmlView: layout (ms) | - | 0.000 |  |
| HtmlView: display list (ms) | - | 0.032 |  |
| HtmlView: canvas items (ms) | - | 0.186 |  |
| HtmlView: updates per frame | - | 0.2 |  |
| canvas draw calls per frame | 123 | 122 | 0.99 |
| canvas objects drawn per frame | 418 | 418 | 1.00 |
| canvas items alive | 124 | 3 | 0.02 |
| nodes (engine) added | 123 | 1 | 0.01 |
| HTML elements | - | 65 |  |
| memory: static, added (KiB) | 1,634 (1,634-1,767) | -696 (-696-771) | -0.43 |
| memory: video, added (KiB) | 848 (848-976) | -1,120 (-1,120--96) | -1.32 |
| click: until the handler ran (ms) | 0.042 (0.041-0.051) | 1.691 (1.334-1.785) | 40.26 |
| click: until the change was drawn (ms) | 12.2 (12.1-12.5) | 15.6 (14.8-16.0) | 1.28 |

## What the first table says

- **Idle costs the same on the CPU** (main menu: 0.10 ms against 0.07 ms), and HtmlView builds screens faster in code
  (0.2 to 0.3 times the build time) but needs 10 to 28 ms to get its first frame ready (style, layout, paint of a fresh view) where a few
  hundred Controls need 2 to 7 ms. Past a thousand elements HtmlView wins the load: the 5,000 row list is ready in 340 ms against
  840 ms, in 146 MB of static memory against 391 MB, and 518 canvas items against 25,007 nodes.
- **A small per-frame edit costs 3 to 8 times more CPU in HtmlView** (HUD 1.4 ms against 0.4, inventory 2.7 against 0.3,
  settings 1.0 against 0.2, tooltips 2.2 against 0.5). About 0.6 ms of every update, whatever the page, is the `sheets` stage: it
  asks the display server for the colour scheme, scale and reduced motion on every update. Layout is a full pass per edit.
- **HtmlView draws with a handful of canvas items but not fewer draw calls**: the HUD takes 35 draw calls against 40 and the
  500 slot inventory 1,001 against 1,502. Its GPU time is higher everywhere, 0.8 to 1.5 ms against 0.1 to 0.5 (card at low
  clocks under Xvfb, so look at the ratio): the shader that serves every box is dearer than a plain rectangle.
- **Scrolling the 5,000 row list is the one clear loss**: 70 ms of CPU per frame against 24 ms. Each wheel notch repaints the
  whole list (10.7 ms of display list and 30.7 ms of canvas items) and spends 28 ms in the scroll handling itself. A click that
  changes one text on it takes 257 ms to draw.
- **A scripted click takes 1.4 to 3 ms to reach the handler in HtmlView** against 0.04 to 0.9 ms for a Control, a constant that
  does not depend on the page; the change is drawn in the next frame on both sides.
- **Transitions are cheaper in HtmlView** (0.12 ms against 1.4 ms of update for 60 cards): the CSS transition runs in the
  engine, where the Tween updates 240 properties from script.
