# Testing the pause menu

`tests/test_pause_menu.gd` checks the pause menu with `HtmlUITester` (a class of the html_ui module): it finds elements by CSS
selector, clicks, holds an action, opens the settings screen, and compares a picture with a golden. `tests/run_tests.gd` is a
runner with no test framework; the same functions run under GUT or GdUnit by calling them from a `test_*` of theirs.

## Running it

Layout, style, input, and the DOM need no window:

```
godot --headless --path modules/html_ui/examples/pause_menu -s res://tests/run_tests.gd
```

The exit code is the number of failed tests. The picture test needs a window with a GPU (a software Vulkan device such as lavapipe
does for CI), and fonts that are the same on every machine, which the pause menu has because its theme loads Inter from the
project:

```
xvfb-run -a godot --path modules/html_ui/examples/pause_menu --rendering-driver vulkan -s res://tests/run_tests.gd -- --pictures
```

## Goldens

`tests/golden/pause_menu.png` is what the menu looks like. To make it, or to take a new one after a deliberate change to the look:

```
xvfb-run -a godot --path modules/html_ui/examples/pause_menu --rendering-driver vulkan -s res://tests/run_tests.gd -- --update-goldens
```

Open the picture, check it, commit it. A run that does not match writes `tests/output/pause_menu.actual.png` and
`pause_menu.diff.png` (the pixels that differ in red over a faded copy of the golden); a CI job keeps `tests/output` as an artifact.
`HTML_UI_TEST_OUTPUT=<dir>` moves them, `HTML_UI_UPDATE_GOLDENS=1` is the same as `--update-goldens`.

The comparison allows 0.3 % of the pixels to differ by more than 2/255 of a channel: the same engine on another GPU or driver
rounds a few edges differently. Make it stricter for a page of flat colours, looser for one with blurs and gradients.
