# html_ui text effects pixel harness (task 292)

Renders `HtmlView` pages with `-godot-typewriter` and `-godot-text-effect` at fixed times (a manual clock, so every run draws the same
frames) in a real window (Vulkan Forward+ on the card, under Xvfb) and checks the pictures. No browser draws these properties, so there
is no Chrome half: the stored frames in `golden/` say "the same as when someone looked at it", and `check.py` says what has to hold of
any correct picture.

```bash
modules/html_ui/tests/text_fx/run.sh              # render and check against bin/godot.linuxbsd.editor.x86_64 of this worktree
modules/html_ui/tests/text_fx/run.sh --selftest   # and prove the checks can fail, on pictures made wrong on purpose
modules/html_ui/tests/text_fx/run.sh --update     # store the frames just rendered as golden (look at results/ first)
```

Run `pb proc godot-native-window` and `pb proc gpu-preflight` first; a black shot is the card's frames not reaching Xvfb
(`pb proc black-frame-check`), not a failing fixture.

| fixture | pictures at | what it shows | invariants |
|---|---|---|---|
| `typewriter` | 0, 0.9, 2.2, 4, 12 s | a dialogue box typing with pauses after punctuation, a `data-pause`, an underline | the picture at each time is a subset of the finished one, more is drawn as time goes on, nothing outside the finished text's area changes |
| `effects` | 0.3, 0.75, 1.6 s | every preset and a custom expression, one line each, a still copy of the wave line beside it | the wave line is taller than its control, the frames differ |
| `bidi` | 0.5, 1, 2.5 s | right to left text, mixed text with a wave, a combining mark and an emoji sequence | golden only |
| `vertical` | 0.3, 0.9 s | vertical lines (sideways and upright) rotated and scaled by effects, each beside a control (task 304) | each effect column has more ink area than its control, and the rotation changes in time |
| `shadow` | 0.3 s | a bold "I" with a text-shadow beside it: no colour of its own, its own colour, `currentcolor`, no effect (task 304) | the shadow bar is in the effect's colour unless it has a colour of its own |
| `generated` | 0, 0.35, 0.9, 1.6, 6 s | `::before` and `::after` (and those of a `<b>`) of a typewriter line (task 304) | nothing at all is drawn at time 0, each picture is a subset of the finished one, ink grows |
| `nested` | 0, 0.5, 1.4, 2.4, 3.2, 8 s | a slow typewriter nested in a quick one (task 304) | the same invariants as `generated` |
| `reduced` | 0.1, 0.7 s | `prefers-reduced-motion: reduce` on the same properties | the two times are one picture, the typed line is whole |

Tolerance: a pixel is off when a channel differs from the golden frame by more than 24, and a frame passes with at most 0.4 % of its
pixels off (the same frames came out 0.000 % off on two runs here). A change of font or text rendering moves every golden frame: look
at `results/` and `--update`.
