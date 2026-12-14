# html_ui Lottie tests

Tests of the `<lottie>` element and of `<img src="x.json">` (`view/lottie_player.*`, `view/html_media.*`, `modules/svg/lottie_renderer.*`,
ThorVG 1.1.3's Lottie loader). They are the `[HtmlUI][Lottie]` cases of `../test_html_ui_lottie.h`:

```bash
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Lottie]*"      # about 3 s, no window, no GPU
LOTTIE_STATS=1 ... --test-case="*[Lottie]*"                                      # prints each frame's difference and the frame costs
LOTTIE_DUMP=<dir> ... --test-case="*fixed frames match*"                         # saves ThorVG's pictures to compare by eye
```

A build with `lottie=no` skips them all (each case says so).

## Samples (`samples/`)

| file | what | licence |
|---|---|---|
| `statemachine.lottie` | a dotLottie with a state machine (`demo`) over a 100x100 animation of three markers and a `button` layer, for the state machine tests | CC0 |
| `circle.lottie`, `image.lottie` | dotLottie zips made by `gen_samples.py` (version 1: `animations/`; version 2: `a/` and `i/`, with a PNG kept as a file in the zip) | CC0 |
| `text.json`, `text_bad_glyph.json` | a text layer set in embedded glyph outlines (`chars`), and the same with a fill inside each glyph (ThorVG cast it to a path and crashed: `thirdparty/thorvg/patches/0003`) | CC0 |
| `circle.json`, `loader.json`, `heart.json`, `tiles.json` | made for this repo by `gen_samples.py` (a moving circle with two markers; a rotating arc with a trim path; a bezier heart; gradient tiles) | CC0 |
| `adrock.json`, `dalek.json`, `starfish.json` | `test/animations/` of [airbnb/lottie-web](https://github.com/airbnb/lottie-web) at commit `bede03d2` (5.13.0), `LICENSE-lottie-web.txt` | MIT (the repository's licence; the files carry none of their own) |

`starfish.json` uses expressions (the load and draw test shows they are skipped without a crash); `adrock.json` and `dalek.json` are
the complex files of the robustness and cost cases.

## References (`references/`, `references.json`, `reference.mjs`)

lottie-web (SVG renderer, MIT) in Chrome 159 draws fixed frames of the samples, device scale factor 1, transparent background:

```bash
LOTTIE_WEB=<lottie.min.js of lottie-web 5.13> PLAYWRIGHT_DIR=<node_modules> node reference.mjs [case ...]
```

The test draws the same frame with ThorVG at the same size and compares them laid over white: the share of pixels where a channel is
more than 40/255 away, and the mean channel difference. Measured (ThorVG 1.1.3, 2026-12-12):

| case | frames | off pixels | mean | limit (off, mean) |
|---|---|---|---|---|
| `circle` 100 px | 0, 15, 30, 59 | 0.000% | 0.03 | 0.05%, 0.1 |
| `loader` 64 px (stroke, trim path, eased keyframes, layer rotation) | 0, 15, 30, 45 | 0.02 to 0.12% | 0.11 to 0.39 | 0.3%, 0.8 |
| `heart` 64 px (bezier fill, colour, scale and opacity keyframes) | 0, 15, 30 | 0.000% | 0.26 | 0.1%, 0.6 |
| `tiles` 96 px (rounded rectangles, linear gradient, rotation) | 0, 12, 24, 47 | 0 to 0.02% | 0.15 to 0.31 | 0.1%, 0.7 |
| `tiles` 256 px | 24 | 0.000% | 0.10 | 0.1%, 0.3 |
| `dalek` 480x270 (masks) | 0, 100, 200 | 0.000%, 0.09%, 0.46% | 0, 0.18, 0.57 | 0.1%, 0.05; 0.2%, 0.4 and 1%, 1.2 |
| `adrock` 345x456 (merge paths) | 0 | 0.58% | 0.21 | 1%, 0.5 |

The limits are tight enough that the same comparison one frame off fails (the case "the pixel check fails for a frame off by one" holds
that for `circle`, `loader`, `heart` and `tiles`). Known differences left out of the table: `adrock.json` at frame 100 is 21% off, because it uses merge paths (38 of them), which
ThorVG 1.1.3 logs as "not supported yet" and skips. `dalek.json` at frame 100 and `adrock.json` used to differ at every frame too, and
that was ours to fix: files made before 4.1.9 keep the colours of fills and strokes as 0 to 255 (alpha included), lottie-web divides
them by 255 on load and ThorVG did not, so a black body came out white. `LottieJson::normalise_legacy_colours()`
(`view/lottie_json.*`) does what lottie-web's `checkColors` does, for files whose `"v"` is below 4.1.9.

## Look (`look.html`, `look.gd`, `project.godot`)

The page of the hand-off video, in a real window (Vulkan, Xvfb); see `look.gd` for the two commands (a still, a clip with `--write-movie`).

## Web check (`web_check/`)

`run.mjs` exports the project in `web_check/` with this tree's editor and nothreads web template (named in its `export_presets.cfg`;
nothing is installed), opens it in headed Chrome on the real adapter (`xvfb-run -a`) and checks: the file loaded, the clock moves, the
`loop` event fires, the dot is in the screenshot, and the console is clean. It prints what a new frame costs in the wasm export.

## State machines (`state_machine_scenarios.json`, `state_machine_reference.json`, `state_machine_reference.mjs`)

`view/dotlottie_state_machine.*` plays dotLottie state machines as dotlottie-rs 0.1.x does (the Rust source is the spec: `src/state_machine/`).
`state_machine_scenarios.json` lists steps (start, inputs, events, pointer events at a position, waits) over `samples/statemachine.lottie`;
`state_machine_reference.mjs` plays them in dotlottie-web (npm `@lottiefiles/dotlottie-web`, 0.83.2, the Rust player in WebAssembly) in
headless Chrome and writes every event and the state after each step to `state_machine_reference.json`. The test case "the events and
states follow dotlottie-web in Chrome" plays the same steps here (a wait is that many 60 Hz frames) and compares both lists:

```bash
DOTLOTTIE_WEB=<dist folder of the npm package> node state_machine_reference.mjs [scenario ...]   # remakes the references
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*StateMachine*"
```

The waits keep 80 ms or more from any moment an event could fall on, so a run in Chrome gives the same list every time (checked three
times). dotlottie-web delivers the start and stop events through a microtask, which puts them after the others: the comparison leaves them out.
dotlottie-web also only reads the machine's events at its animation ticks, so events that were still waiting when `stop` was called are lost
there; no scenario ends on one.
