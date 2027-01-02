# Dialogue UI templates: customising

Six ready-made dialogue UIs play a `.talk` file with no script of yours. Pick one, theme it, or copy it and make it yours. A template is
a page (HTML), a sheet (CSS, every look a `--dlg-*` custom property) and a small script (what a page cannot do). All of it is plain text
in this folder; nothing is compiled.

| Template | Screen script | Page | Sheet | Made for |
| --- | --- | --- | --- | --- |
| 1. Classic box with a portrait | `screens/talk.gd` | `screens/talk.html` | `box.css` | RPGs and adventures: the safe default |
| 2. Speech bubbles | `screens/talk_bubbles.gd` | `screens/talk_bubbles.html` | `bubbles.css` | Barks and chatter in the world, 2D and 3D |
| 3. Visual novel | `screens/talk_novel.gd` | `screens/talk_novel.html` | `novel.css` | Sprites, a name plate, Auto, Skip, a backlog |
| 4. Choice wheel | `screens/talk_wheel.gd` | `screens/talk_wheel.html` | `wheel.css` | Radial replies for a pad or a mouse |
| 5. Subtitles and cinematic bar | `screens/talk_subtitles.gd` | `screens/talk_subtitles.html` | `subtitles.css` | Barks, cutscenes, a timed choice |
| 6. Chat log | `screens/talk_chat.gd` | `screens/talk_chat.html` | `chat.css` | A messenger: history, typing dots |

`base.css` is under all six: it gives every part a look. A template's own sheet only places the parts.

## Play one

```gdscript
var talk := preload("res://ui_kit/screens/talk_novel.gd").new()   # or talk.gd, talk_bubbles.gd, talk_wheel.gd, talk_subtitles.gd, talk_chat.gd
add_child(talk)
talk.dialogue_theme = "parchment"                                  # light, dark, parchment, scifi, or the path of your own sheet
talk.play(preload("res://dialogue/marra.talk"), "start", {"Quest": quest})
talk.finished.connect(func(reason): ...)
talk.cue.connect(func(name, args): ...)                            # `cue camera close_up marra` in the file
```

With no script at all, a page is just bound to a `DialogueRunner`: `view.document = preload(".../talk.html")`, `view.model = runner`,
`runner.start(...)`. The pages call the runner's own `advance()` and `choose(index)`. The script adds what a page cannot do (below).

## The parts

Every template is made of the same parts, named alike, so a sheet written for one carries over to the others.

| Part (class) | What it is | Bound to |
| --- | --- | --- |
| `.dlg` | the root: `data-mood`, `data-speaker`, class `has-choices`, `data-timed` while a reply is timed | `mood`, `speaker_id`, `has_choices` |
| `.dlg-panel` | a styled box (the classic box, the wheel's line) | none |
| `.dlg-name` | the speaker's name, in the speaker's `color` when the file gives one | `speaker`, `color` |
| `.dlg-text` | the line, typed out at the player's text speed | `html` |
| `.dlg-portrait` | the speaker's picture, or their first letter | `portrait` |
| `.dlg-advance` | the continue prompt, with the key or button of the device in use | `can_advance` |
| `.dlg-choices` > `.dlg-choice` | the replies: `.dlg-n` (number), `.dlg-choice-text`, `.dlg-reason`; `.locked` on one that cannot be taken | `choices` |
| `.dlg-timer` > `.dlg-timer-fill` | the time left to answer (when `choice_timeout` is set) | the script |
| `.dlg-sr` | the line for a screen reader, invisible, announced whole | `plain` |
| `.dlg-tool` | a small button (Auto, Skip, Log, Close, New messages) | the script |

Each template adds its own: `.dlg-bubble` and `.dlg-tail` (bubbles); `.dlg-stage`, `.dlg-sprite`, `.dlg-band`, `#backlog` (visual novel);
`.dlg-wheel-ring` and `.dlg-hub` (wheel); `.dlg-bar` and `.dlg-caption` (subtitles); `.dlg-window`, `.dlg-log`, `.dlg-msg`, `.dlg-typing` (chat).
Each sheet's first comment lists its parts. Ids (`#speaker`, `#text`, `#choices`, `#advance`, `#timer`, `#log`) are what the scripts look for.

## The variables

Set them on `:root` in a theme, or on `.dlg` (or any part) in your own rule. Each falls back to the UI kit's tokens (`--ui-*`), so a
dialogue with no theme follows the kit's style (clean, scifi, fantasy, neutral). The names are shared by all six templates.

| Group | Variables |
| --- | --- |
| Colour | `--dlg-bg` (a colour or a gradient), `--dlg-fg`, `--dlg-muted`, `--dlg-accent`, `--dlg-border`, `--dlg-scrim`, `--dlg-name-fg`, `--dlg-focus`, `--dlg-focus-ring` (the focus box-shadow of a reply, a tool, and the advance prompt; `none` hides it), `--dlg-focus-ring-inset` (the log's, inside its edge) |
| Replies | `--dlg-choice-bg`, `--dlg-choice-fg`, `--dlg-choice-hover-bg`, `--dlg-choice-border`, `--dlg-choice-radius`, `--dlg-choice-gap`, `--dlg-locked-opacity` |
| Shape | `--dlg-radius`, `--dlg-border-width`, `--dlg-shadow`, `--dlg-clip` (a `clip-path`: cut corners), `--dlg-pad`, `--dlg-gap`, `--dlg-max-width`, `--dlg-margin`, `--dlg-margin-narrow` (on a phone or in portrait) |
| Type | `--dlg-font`, `--dlg-name-font`, `--dlg-text-size`, `--dlg-name-size`, `--dlg-name-transform`, `--dlg-line-height` |
| Portrait | `--dlg-portrait-size`, `--dlg-portrait-shape` |
| Motion | `--dlg-cps` (set by the script from the player's text speed), `--dlg-speed` (transitions) |
| Box | `--dlg-box-width`, `--dlg-box-gap`, `--dlg-box-align` |
| Bubbles | `--dlg-bubble-bg`, `--dlg-bubble-fg`, `--dlg-bubble-radius`, `--dlg-bubble-max-width`, `--dlg-bubble-tail`, `--dlg-bubble-reply-bg`, `--dlg-bubble-reply-fg`, `--dlg-reply-width` |
| Visual novel | `--dlg-vn-band-bg`, `--dlg-vn-band-height`, `--dlg-vn-sprite-height`, `--dlg-vn-dim`, `--dlg-vn-name-skew`, `--dlg-vn-text-size`, `--dlg-vn-choice-radius`, `--dlg-vn-name-fg` |
| Wheel | `--dlg-wheel-radius`, `--dlg-wheel-squash`, `--dlg-wheel-item-width`, `--dlg-wheel-hub-size`, `--dlg-wheel-item-radius` |
| Subtitles | `--dlg-sub-bar-height` (0 for no bars), `--dlg-sub-bar-bg`, `--dlg-sub-size`, `--dlg-sub-fg`, `--dlg-sub-bg`, `--dlg-sub-outline` |
| Chat | `--dlg-chat-width`, `--dlg-chat-height`, `--dlg-chat-me-bg`, `--dlg-chat-me-fg`, `--dlg-chat-them-bg`, `--dlg-chat-them-fg`, `--dlg-chat-radius`, `--dlg-avatar-size` |

A page's own sheets win over the view's, so a `--dlg-*` set on `:root` inside a sheet that a page links is not seen when a theme sets the
same name. Put yours in a theme file (below), or in a rule that names an element: `.dlg { --dlg-accent: gold; }`.

## Themes

`themes/light.css`, `dark.css`, `parchment.css`, and `scifi.css` are style sheets of `--dlg-*` variables on `:root` and nothing else.

```gdscript
talk.dialogue_theme = "scifi"                     # one of the four
talk.dialogue_theme = "res://ui/my_theme.css"     # or a sheet of your own
```

The theme goes on top of the kit's sheets and stays when the kit's style changes (`UiKit.set_style()`). To make one, copy a theme file and
change values; a theme need not set them all.

## Restyle

1. **A variable.** Change a value in a theme: `--dlg-text-size: 1.4rem;`
2. **A rule for who speaks, or how.** The root carries `data-speaker` and `data-mood`:
   `.dlg[data-speaker="marra"] { --dlg-name-fg: #e6b450; }` and `.dlg[data-mood="afraid"] .dlg-text { color: #ff9a9a; }`
3. **A rule for a part.** Add a sheet after the template's, or put a `<link>` in your copy of the page, and write
   `.dlg-box .dlg-portrait { border-radius: 0; }`. `stylesheets` is an array property and its getter returns a copy, so
   `talk.stylesheets.append(sheet)` changes nothing. Take the array, add to it, and assign it back:

   ```gdscript
   func add_sheet(talk, sheet: CssStyleSheet) -> void:
       var sheets: Array[CssStyleSheet] = talk.stylesheets
       if not sheets.has(sheet):
           sheets.append(sheet)
           talk.stylesheets = sheets

   add_sheet(talk, preload("res://ui/my.css"))
   talk.kit.style_changed.connect(func(_s): add_sheet(talk, preload("res://ui/my.css")))
   ```

   The template rebuilds `stylesheets` (the kit's sheets and the `dialogue_theme` sheet) when it enters the tree, when `dialogue_theme` is
   set and when the kit's style changes, and that drops a sheet you added. So add yours after the node is in the tree and after
   `dialogue_theme` is set, and again from `kit.style_changed` (the template's own handler is connected first, so yours runs after it).

## Replace a part

Copy the template's page next to your game (and its script, if it has one), and change the markup. The page's bound names are the runner's
(`speaker`, `html`, `plain`, `portrait`, `mood`, `color`, `choices`, `has_choices`, `can_advance`, `active`), and its handlers are `advance()` and
`choose(c.index)`; keep those and a part works wherever you put it. For example, to show the portrait big beside the box instead of inside it,
move the `.dlg-portrait` element out of `.dlg-panel` and give it its own rule. To drop a part, delete its element: a reply list you do not
want is replaced by your own buttons that call `choose(i)`.

Choices are `<template bind:for="c in choices" bind:key="c.index">`: `c.text`, `c.html` (BBCode as markup), `c.plain`, `c.index`, `c.enabled`,
`c.locked`, `c.reason`, `c.fallback`, `c.tags`. A locked reply stays in the list, greyed, with its reason, and keeps the focus so that a pad
and a screen reader can read why. The runner refuses it, so no check is needed in the page.

## Build your own

`starter/` holds the least page that works (`starter.html`, `starter.css`, `starter.gd`), each part with a note. Copy the three files, rename
them, and grow it. Its script is `extends "../screens/talk_base.gd"` and one line naming the page: play, stop, accept, the number keys, themes,
Auto, Skip, a timed reply, and the history all come from `talk_base.gd`.

## What the script adds

`talk_base.gd` (every screen script extends it): `play()` and `play_file()`, `stop()`, `is_playing()`, `advance()`, `pick(index)`, the signals
`finished(reason)`, `line_started(line)`, `choice_made(choice)`, `cue(name, args)`, and `history_changed`; `dialogue` (the `DialogueRunner`);
`dialogue_theme`; `auto` and `skip` (go on by themselves; skip stops at replies); `choice_timeout` and `timeout_choice` (a timed reply: the
`[fallback]` reply, or the first that can be taken, when time runs out); `history` (every line and reply so far).

Per template: `talk_bubbles.gd` has `anchor_speaker(id, node)`, `reply_anchor`, `bubble_offset`; `talk_novel.gd` has `stage` and reads a speaker's
`side`, `sprite`, `sprite_<mood>`, and the cues `stage enter|exit|clear`; `talk_wheel.gd` has `stick_axes` and `point_toward(direction)`;
`talk_subtitles.gd` has `auto` on; `talk_chat.gd` has `typing_per_character`, `get_log_text()`, and `scroll_to_newest()`.

## Input, access, and text

- **Mouse and touch:** click or tap the line to finish it, then to go on; click or tap a reply. Targets are at least the kit's touch size.
- **Keyboard:** the accept action finishes and goes on; `1` to `9` take a reply; Tab and the arrows move between replies. **Pad:** the D-pad moves
  the focus, accept takes it; the wheel also follows the left stick.
- **Reduced motion** (the kit's Accessibility setting or the system's): the whole line shows at once, and nothing slides, fades, or bounces.
- **Screen readers:** the box is a dialog; the line is announced once, whole (`.dlg-sr`), not letter by letter; a locked reply says it is
  disabled and why; the chat log is a `role="log"`. The HTML UI's accessibility tree is the check: `godot --headless --html-check`.
- **Text speed:** the player's `gameplay/text_speed` setting (slow, normal, fast, instant) sets `--dlg-cps`; `[pause=500]` and `[wait]` in a line work.
- **Localisation:** static words on a page ("Continue", "Auto", "Skip", "Log", "Replies") are messages the HTML UI translates; the lines
  are the file's, which phase 2 will translate by line id. Right to left works as in any page.
