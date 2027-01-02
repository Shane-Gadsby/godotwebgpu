# UI kit

Ready-made game screens for the HTML UI: main menu, settings (video, audio, gameplay, controls with remapping, accessibility,
language), pause menu, HUD, inventory, dialogue box, shop, loading screen, save slots, credits, game over, and a leaderboard. Each is an
`HtmlView` made of a page, a few components and a script, restyled by one sheet of design tokens.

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
`PanelContainer`, `ProgressBar`) take the same colours, radii, and fonts.

`styles/` has four complete token sheets, the same names with other values: `clean.css`, `scifi.css`, `fantasy.css`, and `neutral.css` (graphite and silver, no hue). Copy one over
`tokens.css` to make it yours, or switch at run time with `kit.set_style("scifi")` (or `"neutral"`) (`""` goes back to `tokens.css`). A game that ships one
look hides the picker with `kit.allow_style_choice = false`.

A rule of your own for a variation (`button.primary`, `button.danger`) is written for an enabled button, `button.mine:where(:not(:disabled)) { ... }`: the
`:where()` adds no specificity, so `button:disabled` still wins on it. Without the guard a disabled button keeps the variation's colours, because
`button.mine` is as specific as `button:disabled` and `button.mine:hover` more so. `tests/gallery/run.sh --pictures` prints a `NOTE` for a state that draws the same as rest.

## Focus rings: restyle them, or hide them

Whatever the keyboard or the pad is on wears a ring: a button, a field, a switch row, the credits roll, the leaderboard, a tree's body, header
and rows, a dialogue reply, tool or prompt, and the chat log. A game changes any of them from its own sheet, without editing the kit.

- **Tokens** (`tokens.css`, or a preset in `styles/`): `--ui-focus` (the border colour a focused control takes), `--ui-focus-ring` (a `box-shadow`
  around it), `--ui-focus-ring-inset` (the same inside the edge, for what the window or its own scrolling would clip: the credits roll, the tree),
  `--ui-focus-ring-danger` (a danger button) and, for the dialogue box, `--dlg-focus-ring` and `--dlg-focus-ring-inset` (they fall back to a ring of
  `--dlg-focus`). Any box-shadow works: a colour, a width, a glow, two layers, a gap (`0 0 0 2px #000, 0 0 0 4px gold`). `--ui-selected-ring` is the
  mark of the selected hotbar or inventory slot: it is not a focus look, so hiding the rings leaves it.
- **Plain rules**: the kit's focus rules weigh no more than one type or class and the state (`button:focus`, `.ui-credits-scroll:focus-visible`),
  so a rule of yours with that shape wins when your sheet comes after the kit's: `button:focus-visible { box-shadow: 0 0 0 3px gold; border-radius: 0; }`,
  `.ui-tree-row:focus-visible { box-shadow: none; }`. Write the element in it: a bare `:focus-visible { box-shadow: none }` is lighter than the
  kit's `button:focus` and loses. A danger button has its own rule, `button.danger:focus`: write that selector for it. A dialogue reply's border
  and fill in focus are `.dlg .dlg-choice:focus`; its ring is the lighter `.dlg-choice:focus`.
- **An outline**: the outline the engine would draw is switched off on every ringed element by a rule that weighs nothing, so
  `:focus-visible { outline: 3px dashed gold; outline-offset: 2px; }` shows on all of them, and so does any rule of yours that names an element.
  Checkboxes, sliders, links, and tabs have no kit ring and keep the engine's `:focus-visible` outline: the same rule restyles them.
- **Hide them all**:

```css
:root { --ui-focus-ring: none; --ui-focus-ring-inset: none; --ui-focus-ring-danger: none; --dlg-focus-ring: none; --dlg-focus-ring-inset: none; }
:focus-visible { outline: none; }
```

  A button still takes the focus colour on its border and a hover fill; a rule such as `button:focus { border-color: var(--ui-border); background: var(--ui-surface-raised); }` takes
  those too. **Think twice before hiding the rings**: focus still moves with the keys and the pad, but a player who cannot see where it is cannot play by keyboard or pad.
  Keep some focus look (the border, a fill, a ring of your own) on everything a player reaches.

Where your sheet goes: a page's `<link>` or `<style>` after the kit's wins a plain rule by order. A token is safest in `tokens.css` (the file to edit), or on `body` or a
screen (`body { --ui-focus-ring: ... }`): a preset added by `kit.set_style()` is a string that beats the page's sheets, so a `:root { --ui-focus-ring }` in a linked sheet loses to it.

Fonts are Inter and JetBrains Mono (SIL Open Font License, licences in `fonts/`). Name your own in `--ui-font`.

## Pages link their own sheets

Each page has `<link rel="stylesheet" href="../tokens.css">` and `../kit.css`, so a page opens right, in the editor's preview and under
`godot --html-check`, without a script putting the sheets on the view. The look you pick (`kit.set_style(...)`) is then added over the linked
`tokens.css` with `HtmlView.add_stylesheet_string()`, which wins over a linked sheet; `kit.get_sheets()` is still there for a page that links
nothing (the dialogue box, which still gets its sheets from the script). `godot --headless --path <your project> --html-check --size=1280x720 --size=390x844`
reports contrast, target size, and text that does not fit for every screen; the kit's own pages pass it with no error and no warning.

## What is wired

- **Settings** (`scripts/settings.gd`): every row of the Settings screen is a key (`audio/master`, `video/vsync`, ...) with a default.
  A change is applied at once to the engine (window mode, resolution, vsync, frame limit, 3D render scale, anti-aliasing, interface
  scale, audio buses, locale, the `html_ui/accessibility/*` project settings), saved to `user://ui_kit_settings.cfg` (only what differs
  from the default) and announced by `settings.changed`. Read your own values with `kit.settings.get_value("gameplay/invert_y")`.
  A changed display mode or resolution asks "Keep these display settings?" and goes back after ten seconds.
- **Remapping** (`scripts/input_bindings.gd`): each action has a keyboard and mouse slot and a gamepad slot. A capture takes the next key,
  mouse button, pad button, or stick direction (Escape or Back cancels), a clash with another action of the same context asks Swap,
  Replace or Cancel, and the layout is saved to `user://ui_kit_input.cfg` as plain data. `kit.input.configure(...)` lists your actions;
  the InputMap at that moment is the default binding.
- **Navigation**: arrow keys, D-pad, and Tab reach every control; a switch is a button that reads On or Off so the arrows treat it like
  any row; the shoulder buttons (and Page Up, Page Down) change section on Settings and Inventory. Prompts in each action bar are
  `<godot-input>` and show the glyphs of the device in use.
- **Languages**: every text is an English message translated by the Translation resources in `strings.gd` (French, German, Spanish
  and a pseudo-locale, `en_XA`, that stretches text to show what would not fit). Add a language by adding a table there, or use your
  own Translation resources: the messages are the English texts.
- **Accessibility**: pages have roles, names, and labels; text size, reduced motion, contrast, colour-vision filter, and quieter sounds
  are on the Accessibility tab; every target is at least 2.75 rem and rows stack on a phone.
- **Sizes**: layout is in `rem` and follows the root font size, so 720p and 4K (with the project's `canvas_items` stretch) lay out the same,
  and a window under 820 px wide or in portrait stacks columns.

## Components

`<ui-meter label="Health" kind="health" value="80" max="100">` is a HUD bar; `<ui-rebind action="jump">` is a row of the Controls tab.
`<ui-tree label="Inventory" bind:attr.nodes="items" bind:attr.columns="columns" checkboxes multiple>` is a tree with columns, check boxes, inline editing,
sorting and resizable columns, on a virtual list (100,000 nodes cost the rows in view); the top of `components/ui-tree.gd` lists its data, keys, and signals.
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
| Talk, six templates that play a `.talk` file (box, bubbles, visual novel, choice wheel, subtitles, chat log) | `screens/talk.gd`, `talk_bubbles.gd`, `talk_novel.gd`, `talk_wheel.gd`, `talk_subtitles.gd`, `talk_chat.gd` | `play(resource, node, context)`, `stop()`, `dialogue_theme`; `finished`, `cue`, `line_started`, `choice_made`. Parts, variables, themes, and how to build your own: `dialogue/CUSTOMISING.md` |
| Shop | `screens/shop.gd` | `open(data)`; `bought`, `sold` |
| Loading | `screens/loading.gd` | `set_progress(fraction, text)`, `set_tips(list)`, `game_name`, `wait_for_input`; `finished` |
| Save slots | `screens/save_slots.gd` | `open("save" or "load", saves, capacity)`; `save_requested(id)`, `load_requested(id)`, `delete_requested(id)`, `closed` |
| Credits | `screens/credits.gd` | `set_sections(list)`, `game_name`, `speed`; `link_requested(url)`, `finished`, `closed` |
| Game over | `screens/game_over.gd` | `show_result({heading, reason, stats, kind, can_retry, can_load})`; `retry_requested`, `load_requested`, `menu_requested` |
| Leaderboard | `screens/leaderboard.gd` | `set_scopes(list)`, `set_entries(list)`, `set_loading()`, `set_error(text)`, `jump_to_me()`; `scope_changed(id)`, `closed` |

The five newest screens are written the way the guide says to write a page: the script is the model (`model = self`), the page binds to its
variables and lists (`bind:for`, `bind:class.-selected`, `{{ }}`) and handlers are `on:click="_method(arg)"`, so there is no `inner_html`
and no listener to put back after a rebuild. The leaderboard is a `bind:virtual` list (rows 48 px tall, only the ones in view are built),
the save slots format their dates with `HtmlUI.format_date` and show a thumbnail picture a game writes at run time (`reload_image()` if
it rewrites the same file within a second), the credits roll with `scroll_to` and stop for reduced motion, for the wheel and on accept, and a
link in them is passed on through `link_requested` only when it is an http or https address (the engine opens nothing: the game decides).

Each screen's script starts with a comment that says how to use it. An item's or a hotbar slot's `icon` is an image path (it has a `/` in it) or a short text; a text icon is the stand-in until the game has art.
