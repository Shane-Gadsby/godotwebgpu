# AT-SPI harness (html_ui accessibility, task 218)

`run.sh` starts a Godot window with an `HtmlView` on a private session bus and a private Xvfb, listens on the AT-SPI bus
(`listen.py`) and, when installed, runs Orca 46 beside it. `check.py` then says whether

- every `announce()` and live region change reached the bus as an `object:announcement` event (polite 1, assertive 2), the same text
  twice as two events, and Orca spoke each one;
- the Text interface of an `input` and a `textarea` reads the text, the caret offset, the selection and the line at the caret,
  and the caret and selection events are raised.

```bash
modules/html_ui/tests/accessibility_atspi/run.sh [--binary <godot>] [--out <dir>] [--no-orca]   # about 50 s, exit 77 when a tool is missing
modules/html_ui/tests/accessibility_atspi/run.sh --out <dir of a run> --selftest                 # the checks on an empty log must all fail
```

Needs an editor built with AccessKit (`scons ... webgpu=yes dlss=no` and `bin/build_deps/accesskit`, so not `accesskit=no`),
`python3-gi` with the Atspi typelib, `dbus-run-session`, `Xvfb` and `xdotool`. Xvfb has no window manager, so `xdotool` gives the
window the input focus, and AccessKit raises focus and caret events only in a focused window. Speech goes to the `claude_silent`
sink (`PULSE_SINK`), never the speakers; without that sink Orca is not started. The debug log of Orca (`SPEECH OUTPUT` lines) is the
evidence of what it would have said.

What each layer does, from the investigation: AccessKit's AT-SPI adapter raises `object:announcement` when a node with a live mode
appears with a name or changes its name, and a `Label` (Godot's static text) takes its name from its *value*, so an element given
only a name (what `Window.accessibility_announcement` did) says nothing; and a container whose text changed (what a DOM live region
is) has no name at all. Orca 46 speaks `object:announcement` as it is. So `HtmlView` makes a short-lived live static-text element
for every announcement.

## Not tested here: NVDA, Narrator, VoiceOver

No Windows or macOS machine was available, so none of these is claimed to work. The AccessKit adapters for them are the ones the
engine ships (`accesskit_windows` for UIA, `accesskit_macos` for NSAccessibility); the tree they get is the same one Orca reads.
What to check on each, with `modules/html_ui/tests/accessibility_atspi/project` (the probe page) or any `HtmlView` page:

| Check | NVDA (Windows 11, UIA) | Narrator | VoiceOver (macOS) |
|---|---|---|---|
| Start | NVDA 2025+, Firefox and Chrome closed, speech viewer on (NVDA menu, Tools) | Win+Ctrl+Enter, Narrator log on | Cmd+F5, VoiceOver Utility, caption panel on |
| The window is found | the title is read when the game window gets focus | the same | the same, rotor lists a web content or group |
| Tab through the page | name, role and state of each control (button, link, check box, edit) are spoken | the same | the same, "text field", "button" |
| `announce("x")` and a `role="status"` / `aria-live` change | spoken without moving focus, an alert interrupting | spoken (UIA live region, `LiveRegionChanged`) | spoken (an announcement notification) |
| The same `announce` text twice | spoken twice | spoken twice | spoken twice |
| Text field: type, arrow keys, Shift+arrows | each character, the character at the caret, the selected text, "selected" | the same | the same; Cmd+A reads the whole selection |
| A textarea: Up and Down | the line at the caret is read | the same | the same |
| `aria-current="page"`, `aria-orientation` | is "current page" spoken (the AccessKit UIA adapter reads it; its AT-SPI and macOS adapters do not) | the same | is the orientation of a toolbar or list announced |
| Forced colours | with a High Contrast theme `forced-colors` matches and the focus ring is drawn in the theme's Highlight | the same | Increase Contrast: does `prefers-contrast` match (VoiceOver has no forced colours) |
| Target size audit, `HtmlView.audit_accessibility()` | not a screen reader check | | |

For each row note the version of the screen reader and of Windows or macOS, what was spoken, and a screenshot of the speech viewer or
caption panel. A row that is not spoken is a bug: attach the engine's `--verbose` log and the screen reader's own log.
