# UI kit

Ready-made game screens for the HTML UI: main menu, settings (video, audio, gameplay, controls with remapping, accessibility,
language), pause menu, HUD, inventory, dialogue box and shop. Each is an `HtmlView` made of a page, a few components and a script,
restyled by one sheet of design tokens.

## Start

1. **Project > Tools > Add UI Kit...** copies this folder into your project (`res://ui_kit/`) with the look you pick. Or copy the
   `ui_kit` folder by hand.
2. Show a screen:

```gdscript
const UiKit := preload("res://ui_kit/kit.gd")
const MainMenu := preload("res://ui_kit/screens/main_menu.gd")

func _ready() -> void:
	var kit := UiKit.get_instance()          # starts the kit: translations, saved settings, saved key bindings
	kit.input.configure([                    # the actions the Controls tab lists
		{"action": "jump", "label": "Jump", "group": "Movement"},
	])
	var menu := MainMenu.new()
	menu.new_game_requested.connect(_start_game)
	$Stack.push(menu)                        # an HtmlScreenStack; screens also work in any Control
```

`demo/` (in the kit's source project) wires every screen to a small fake game: read `demo/demo.gd` for the glue a game writes.

## One file restyles everything

`tokens.css` holds custom properties (`--ui-accent`, `--ui-radius`, `--ui-font`, ...) and nothing else. `kit.css` holds every rule and
reads only those properties; it names no colour. Change a value in `tokens.css` and every open screen follows, and so does the project
Theme: `theme.tres` reads `ui.css`, which imports `tokens.css` and `kit.css`, so native Controls (`Button`, `Label`, `LineEdit`,
`PanelContainer`, `ProgressBar`) take the same colours, radii and fonts.

`styles/` has four complete token sheets, the same names with other values: `clean.css`, `scifi.css`, `fantasy.css` and `neutral.css` (graphite and silver, no hue). Copy one over
`tokens.css` to make it yours, or switch at run time with `kit.set_style("scifi")` (or `"neutral"`) (`""` goes back to `tokens.css`). A game that ships one
look hides the picker with `kit.allow_style_choice = false`.

Fonts are Inter and JetBrains Mono (SIL Open Font License, licences in `fonts/`). Name your own in `--ui-font`.

## What is wired

- **Settings** (`scripts/settings.gd`): every row of the Settings screen is a key (`audio/master`, `video/vsync`, ...) with a default.
  A change is applied at once to the engine (window mode, resolution, vsync, frame limit, 3D render scale, anti-aliasing, interface
  scale, audio buses, locale, the `html_ui/accessibility/*` project settings), saved to `user://ui_kit_settings.cfg` (only what differs
  from the default) and announced by `settings.changed`. Read your own values with `kit.settings.get_value("gameplay/invert_y")`.
  A changed display mode or resolution asks "Keep these display settings?" and goes back after ten seconds.
- **Remapping** (`scripts/input_bindings.gd`): each action has a keyboard and mouse slot and a gamepad slot. A capture takes the next key,
  mouse button, pad button or stick direction (Escape or Back cancels), a clash with another action of the same context asks Swap,
  Replace or Cancel, and the layout is saved to `user://ui_kit_input.cfg` as plain data. `kit.input.configure(...)` lists your actions;
  the InputMap at that moment is the default binding.
- **Navigation**: arrow keys, D-pad and Tab reach every control; a switch is a button that reads On or Off so the arrows treat it like
  any row; the shoulder buttons (and Page Up, Page Down) change section on Settings and Inventory. Prompts in each action bar are
  `<godot-input>` and show the glyphs of the device in use.
- **Languages**: every text is an English message translated by the Translation resources in `strings.gd` (French, German, Spanish
  and a pseudo-locale, `en_XA`, that stretches text to show what would not fit). Add a language by adding a table there, or use your
  own Translation resources: the messages are the English texts.
- **Accessibility**: pages have roles, names and labels; text size, reduced motion, contrast, colour-vision filter and quieter sounds
  are on the Accessibility tab; every target is at least 2.75 rem and rows stack on a phone.
- **Sizes**: layout is in `rem` and follows the root font size, so 720p and 4K (with the project's `canvas_items` stretch) lay out the same,
  and a window under 820 px wide or in portrait stacks columns.

## Components

`<ui-meter label="Health" kind="health" value="80" max="100">` is a HUD bar; `<ui-rebind action="jump">` is a row of the Controls tab.
They are registered by `kit.start()`.

## Screens

| Screen | Script | Signals and calls |
|---|---|---|
| Main menu | `screens/main_menu.gd` | `continue_requested`, `new_game_requested`, `settings_requested`, `quit_requested`; `set_title()`, `has_save` |
| Pause menu | `screens/pause_menu.gd` | `resume`, `settings_requested(tab)`, `quit_to_menu` |
| Settings | `screens/settings.gd` | `closed`; `show_tab("controls")` |
| HUD | `screens/hud.gd` | `set_meter`, `set_objective`, `set_ammo`, `notify`, `show_interact`, `set_hotbar` |
| Inventory | `screens/inventory.gd` | `set_items`, `set_gold`; `item_used`, `item_equipped`, `item_dropped` |
| Dialogue (a list of lines in code) | `screens/dialogue.gd` | `start(lines)`; `choice_made`, `finished` |
| Talk, six templates that play a `.talk` file (box, bubbles, visual novel, choice wheel, subtitles, chat log) | `screens/talk.gd`, `talk_bubbles.gd`, `talk_novel.gd`, `talk_wheel.gd`, `talk_subtitles.gd`, `talk_chat.gd` | `play(resource, node, context)`, `stop()`, `dialogue_theme`; `finished`, `cue`, `line_started`, `choice_made`. Parts, variables, themes and how to build your own: `dialogue/CUSTOMISING.md` |
| Shop | `screens/shop.gd` | `open(data)`; `bought`, `sold` |

Each screen's script starts with a comment that says how to use it. An item's or a hotbar slot's `icon` is an image path (it has a `/` in it) or a short text; a text icon is the stand-in until the game has art.
