# html_ui pixel harness

Compares what `HtmlView` draws with what Chrome draws, pixel by pixel, for 2D CSS. The parity harness next door
(`../parity/`) compares geometry only; this one is for paint: border images, image filtering, sprite sheets, gradients,
and anything later that has a Chrome equivalent and a picture.

Fixtures are 400x300 pages with no text (so no font can differ), `body{margin:0}`, art from `art/` (made by `make_art.py`,
committed). Chrome is headless (a raster of 2D CSS; no GPU is involved, `pb proc browser-headless`) except for the fixtures listed in
`chrome_gpu.txt`, the ones with a blur: headless Chrome's software blur is 4% to 6% narrower than the GPU's, so those are shot by headed Chrome
on the card (`pb proc browser-gpu`; `run.sh` gives it a hidden display, and `chrome_shot.mjs` stops with exit status 2 if the adapter is a
software one). `PIXEL_CHROME_GPU=0 run.sh` shoots them headless again. Godot is a real window
under Xvfb on Vulkan Forward+ on the card (`pb proc godot-native-window`; run `pb proc gpu-preflight` first, and
`pb proc black-frame-check` when a Godot shot is blank).

## Run

```bash
modules/html_ui/tests/pixel/run.sh                              # all fixtures, against bin/godot.linuxbsd.editor.x86_64 of this worktree
modules/html_ui/tests/pixel/run.sh bi_stretch image_rendering_nearest
modules/html_ui/tests/pixel/run.sh --no-chrome                  # reuse results/chrome (Chrome only changes with a fixture or a Chrome update)
modules/html_ui/tests/pixel/run.sh --binary /path/to/godot
python3 modules/html_ui/tests/pixel/compare.py --json          # compare what is in results/ again
```

Pictures land in `results/chrome`, `results/godot` and `results/diff` (off pixels in red over a faint copy of Chrome's shot);
the folder is git-ignored. Exit status 1 when a fixture is outside its tolerance.

The pieces:

- `chrome_shot.mjs`: Playwright with the system Chrome (else its chromium), 400x300, device scale factor 1, serves this folder over
  http. A fixture named in `chrome_gpu.txt` (a name, or a prefix ending in `*`; `_2x` and `sb_` ones stay headless) is shot by a headed Chrome on
  the real card instead. Finds an existing Playwright install like `../parity/chrome_dump.mjs` does (`PLAYWRIGHT_DIR=<node_modules>`).
- `shot.gd` and `project.godot`: a `SceneTree` script and its own project. One `HtmlView` per fixture (`load_html_string(text, path)`,
  so `url(../art/x.png)` resolves against `res://fixtures`), saves the window's picture.
- `compare.py`: a pixel is off when a channel differs by more than `channel`; a fixture passes when the share of off pixels is at
  most `off` and the mean absolute difference at most `mean` (`tolerances/<fixture>.json`; `tolerances.json` has the `default` and the `*` prefixes).
- `run.sh`: ties them together, with silent audio and a hidden display.

## What the numbers mean (2026-12-12, Chrome 159, RTX 4080 SUPER)

| fixture | off pixels | why not exactly 0 |
|---|---|---|
| `bi_repeat_exact`, `image_rendering_nearest`, `sprite_sheet` | 0.000% | exact: whole-pixel tiles and nearest filtering are the same pixels in both |
| `bi_stretch` | 0.000% (max channel 14) | scaled pieces are bilinear in both, with a texture of their own per piece so the next piece cannot leak in |
| `bi_gradient` | 0.000% | the gradient pieces are the engine's gradient shader laid so each piece lands on its slice |
| `bi_fill_width_outset` | about 0.5% | the middle, `fill` with `round`: tile edges at fractions of a pixel |
| `bi_repeat` | about 2.3% | `round` and `space` with fractional tiles: Skia anti-aliases a tile's edge, canvas quads land on whole pixels, one column of difference per tile |
| `image_rendering_smooth` | 0.002% (max channel 33) | upscaling with the sampler's bilinear against Skia's, a few levels along edges |
| `bi_inline` | about 0.7% (max channel 83) | border-image on a box cut over lines: slice (the strip clipped to each fragment) and clone, with and without `fill`; what is left is the inline-blocks' edges, a pixel off vertically |
| `bi_table_collapse` | 0.13% | collapsed borders ignore a border image (Chrome draws the collapsed border), a separated table draws it |

`filter_shift` has text too (the counts over its icons, Inter Bold from `fonts/` through an `@font-face`, never a generic `sans-serif`: Chrome maps that to Arimo through fontconfig and HtmlView draws its own default, and the two "1"s differ in shape, 1.12% off against a 1% limit until the font was named). Its tolerance has a `blur` of 0.8 px, the harness's way for glyph edges (Skia and FreeType agree on where a glyph is, not on its edge), and measures 0.57%; a group drawn 2 px off in one row of icons fails it at 3.7%.

`button_text_centred` is the one fixture with text (Inter from `fonts/`, the same file in both): buttons with the padding a sheet uses to centre a button's text optically, so a text that sits a pixel off in HtmlView against Chrome is off pixels. Its tolerance is tight (0.92% measured, 1.05% allowed): moving the text of half the buttons by 2 px in Chrome's picture alone gives 1.19% and fails it. `../theme_stylesheet/button_centre.sh` measures the same thing in numbers, native Buttons included.

Add a fixture: copy a small one in `fixtures/`, keep it text-free, `run.sh <name>`, look at `results/diff/<name>.png`, give it an
entry in `tolerances/<fixture>.json` when it is a smooth one, and commit the fixture. Prove it can fail once (change what the Godot side draws,
see FAIL, change it back): the exact fixtures failed at 14% and 9.6% off when the slice was 15 instead of 16 and when
`pixelated` was removed.

## filter, backdrop-filter, mix-blend-mode (task 179)

Chrome draws these the same way, so they are compared pixel by pixel like the rest. Measured on Forward+ (Vulkan, the card), Chrome 159:

| fixture | what | off pixels | mean | max channel |
|---|---|---|---|---|
| `filter_blur` | blur(1.5px) to blur(25px) | 0.000% | 0.33 | 7 |
| `filter_color` | the eight colour functions and three chains | 0.021% | 0.21 | 31 |
| `filter_dropshadow` | alpha-shaped drop-shadow on a PNG and boxes, double glow | 0.129% | 0.38 | 68 |
| `filter_nested` | rounded overflow clip, opacity and transform on a filtered element | 0.5% | 0.91 | 137 |
| `backdrop_blur` | three overlapping frosted panels | 0.12% | 1.39 | 92 |
| `backdrop_shapes` | circle, elliptic radii, rotated, 30px blur, own opacity | 0.005% | 1.67 | 54 |
| `blend_modes` | all 16 blend modes over a gradient | 0.19% | 0.45 | 63 |
| `blend_context` | z-index contexts, rotation, opacity, a faded ancestor, isolation | 0.23% | 0.37 | 81 |
| `blend_alpha` | plus-lighter and translucent sources | 0.085% | 0.23 | 52 |

Where the rest comes from: a blur of more than a few pixels reads the engine's own blurred mip levels of the back buffer
(`filter_effects.cpp`), so its kernel is the engine's, not Skia's; the corners of a rounded backdrop panel are anti-aliased
differently; the blurred copy of a clipped corner (`filter_nested`) is not rounded, only the unblurred read is. On Forward
Mobile (raster mip filter) `filter_nested` and `backdrop_blur` are about 0.1 over their means.

`look/fx_*.html` and `look_fx.gd` / `look_chrome.mjs <page>` make the look hand-off pictures (800x600 side by side with Chrome);
`look_fx.gd --video fx_hover --toggle c1,c2,c3,t1,t2,t3` plays a hover transition of filter and backdrop-filter for
`--write-movie`.

## Controls in states (task 248)

The `form_*` fixtures put controls in Chrome's default look and its states (`form_text_hover`, `form_button_active`, `form_check_focus`,
`form_dark_*` for `color-scheme: dark`). A fixture names its state in `<meta name="godot-state" content="hover:#a">` (`hover`, `active` =
held down, `focus`, `focusvisible` = reached from the keyboard, so a button shows its ring; several are joined with `;`); `chrome_shot.mjs`
does it with Playwright's mouse and keyboard, `shot.gd` with input events and `focus_next_element()`. A form fixture is a few small
controls on a large page, so its tolerance entry has a `region` ([x0, y0, x1, y1]): `compare.py` judges that part only, with 0.3% to
2.6% of its pixels off (rounded corners, an anti-aliased ring, the thumb of a range; the text-free controls are 0.07 to 0.12%) and
a mean of 0.2 to 1.7 levels; each is 1.35 times what it measured, so a control drawn with another edge colour or radius fails
(tried: an edge of #a0a0a0 and a button radius of 8 px took form_text_rest to 3.2% and form_button_rest to 1.1%). The pages are
text-free where they can be (a select or a button with a label would compare two rasterisers of the same glyphs), and every box sits
on a whole pixel: Chrome snaps boxes to the pixel grid when it paints, HtmlView does not, so a control at a fractional position is
blurred on one side only.
## View transition frames (task 228)

`vt_run.sh <page> ...` compares a view transition frame by frame with Chrome. A page in `vt/` carries its own script as meta tags:
`<meta name="vt-change" content="selector|attribute|value">` (what the update callback does), `vt-times` (milliseconds to shoot at) and
`vt-navigate` (instead of a change: leave for that page, both having `@view-transition { navigation: auto }`). `vt_chrome.mjs` starts the
transition in Chrome, pauses every animation and sets them all to each time; `vt_shot.gd` does the same in a window with the view's clock
driven by hand (`_set_manual_clock`, `process_frame_for_test`). Results are `<page>_t<ms>.png` in `results/chrome` and `results/godot`, compared
by `compare.py` with the default tolerance. `--size WxH --fps N` (both halves, `--out <dir>`) shoots every frame at that rate instead, for a video.

| page | what it covers | off pixels |
|---|---|---|
| `vt_fade` | the root cross-fade (plus-lighter), a named element moving and changing size and colour | 0.3% at most |
| `vt_live` | a new element that animates while the transition runs: its image and its group's end rectangle follow it | 0.4% at most |
| `vt_nav` | the same across two pages loaded into the view | 0.3% at most |

Proved to fail without the change: with the old and new image drawn over each other (no plus-lighter) `vt_fade` is 3.9% off with a mean of 14;
with the new image captured once, `vt_live` is 14% off at the end; without navigation, `vt_nav` shows the new page at once (100% off).
