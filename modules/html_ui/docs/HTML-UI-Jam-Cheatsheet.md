> **Coding agent?** Work from `HTML-UI-Agent-Guide.md` in this folder: its code, its CSS lists, and its API names are run against the engine by `tests/agent_guide/run.sh`. This page covers the same ground for people and is checked by hand; where they disagree, the guide wins.

Ten things a game UI needs, as snippets to paste. Every one is used in the `jam_ui` example project
(`modules/html_ui/examples/jam_ui/`), where you can see it working.

Each snippet assumes a scene whose root is an `HtmlView` with a script, and a page linked from its `document` property.

## 1. A button that reacts

```html
<button class="btn" on:click="_on_play">Play</button>
```

```css
.btn { padding: 0.75rem 1.5rem; background: #232b47; border: 2px solid #36426e; border-radius: 0.5rem; color: #eaf0ff;
	transition: background-color 0.15s ease-out, transform 0.12s ease-out; }
.btn:hover, .btn:focus-visible { background: #ffb02e; color: #261a00; transform: translateY(-2px); }
.btn:active { transform: translateY(1px); }
```

```gdscript
func _on_play() -> void:
	get_tree().change_scene_to_file("res://level_1.tscn")
```

Hover, keyboard focus, and a gamepad all reach the same rule. Put the `transition` on the base rule so it plays both ways.

## 2. A palette in one place

```css
:root {
	--ink: #eaf0ff;
	--panel: #1a2036;
	--accent: #ffb02e;
	--radius: 0.5rem;
}
.panel { background: var(--panel); color: var(--ink); border-radius: var(--radius); }
```

Restyle the game by changing the block at the top.

## 3. Centre something

```css
html, body { height: 100%; margin: 0; }
.screen { display: grid; place-items: center; height: 100%; }
```

For a menu column, use flex instead: `display: flex; flex-direction: column; align-items: center; justify-content: center;
gap: 1rem;`.

## 4. A health bar driven from script

```html
<div class="bar"><div class="fill" id="health"></div></div>
```

```css
.bar { position: relative; width: 20rem; height: 1.5rem; overflow: hidden; background: #0008; border-radius: 999px; }
.fill { position: absolute; inset: 0 auto 0 0; width: 100%; background: #22c55e; transition: width 0.3s ease-out; }
.fill.low { background: #e11d48; }
```

```gdscript
@onready var _health: HtmlElement = get_element_by_id("health")

func set_health(hp: int, max_hp: int) -> void:
	_health.set_style("width", "%d%%" % (100.0 * hp / max_hp))
	_health.toggle_class("low", hp * 100 <= max_hp * 30)
```

## 5. A score counter

```html
<span id="score">000000</span>
```

```gdscript
func _on_score_changed(score: int) -> void:
	get_element_by_id("score").text_content = "%06d" % score
```

Update on change, not in `_process()`. Use `text_content` for anything that is not your own markup.

## 6. Put a Godot Control in the page

```html
<godot-slot name="minimap" class="minimap"></godot-slot>
```

```css
godot-slot { display: block; }
.minimap { width: 9rem; height: 9rem; border: 3px solid #36426e; border-radius: 50%; }
```

Add a `TextureRect` (or a `SubViewportContainer`, or any Control) as a child of the `HtmlView` and name the node
`minimap`. It is sized to the slot's content box. A child no slot names is hidden.

## 7. A grid of slots from script

```css
.grid { display: grid; grid-template-columns: repeat(6, 4.5rem); grid-auto-rows: 4.5rem; gap: 0.5rem; }
.slot { border: 2px solid #36426e; border-radius: 0.5rem; }
.slot:hover { border-color: #ffb02e; }
.slot.selected { border-color: #ffb02e; box-shadow: 0 0 1rem #ffb02e80; }
```

```gdscript
func build(items: Array) -> void:
	var grid := get_element_by_id("grid")
	grid.inner_html = ""                                  # clear
	for i in items.size():
		var slot := create_element("div")
		slot.add_class("slot")
		slot.set_attribute("tabindex", "0")               # focusable: Tab, D-pad, Enter
		slot.add_event_listener("click", _on_slot.bind(i))   # _on_slot(event, i)
		grid.append_child(slot)

func _on_slot(_event: HtmlEvent, index: int) -> void:
	print("picked ", index)
```

For rows that follow game data, `bind:for` with a `bind:key` on a `<template>` is shorter and cheaper than building elements
by hand ([Scripting](HTML-UI-Scripting#data-binding)).

## 8. A tooltip

```html
<div class="slot"><span class="tip">Rusty key</span></div>
```

```css
.slot { position: relative; }
.tip { position: absolute; bottom: 100%; left: 0; display: none; padding: 0.5rem 0.75rem; background: #0b0f1d;
	border-radius: 0.5rem; pointer-events: none; }
.slot:hover .tip, .slot:focus-visible .tip { display: block; }
```

Pure CSS. The same two lines make it show for keyboard and gamepad focus. For a plain tooltip, `title="Rusty key"` on the
element is enough, and a menu or a tooltip that must stay on screen is a `popover` with anchor positioning
([Agent Guide](HTML-UI-Agent-Guide), section 7).

## 9. A toggle and a segmented choice

```html
<button class="toggle" data-option="subtitles" on:click="_on_toggle">Off</button>
```

```css
.toggle { padding: 0.5rem 1rem; border-radius: 999px; background: #151a2e; color: #8f9bc4; }
.toggle.on { background: #ffb02e; color: #261a00; }
```

```gdscript
func _on_toggle(event: HtmlEvent) -> void:
	var button := event.current_target
	var on := not button.has_class("on")
	button.toggle_class("on", on)
	button.text_content = "On" if on else "Off"
	Game.options[button.get_attribute("data-option")] = on
```

The state is a class. For a row of choices, remove `on` from every sibling and add it to the one clicked, comparing
`data-value` attributes (not the handles).

## 10. A scrolling list

```html
<ol class="rows" id="rows"></ol>
```

```css
.panel { display: flex; flex-direction: column; height: 85%; }
.rows { flex: 1; min-height: 0; margin: 0; padding: 0; overflow-y: auto; list-style: none; }
```

```gdscript
for entry in scores:
	var row := create_element("li")
	row.text_content = "%s  %d" % [entry.name, entry.score]
	rows.append_child(row)
players_row.scroll_into_view()
```

The two lines that make it scroll are `min-height: 0` (so a flex child may be shorter than its content) and `overflow-y:
auto`. The mouse wheel, touch drag, and the arrow keys then scroll it.

## Also useful

**Gamepad prompts.** Show different hints when a controller is connected:

```css
.pad { display: none; }
@media (input: gamepad) { .pad { display: inline; } .key { display: none; } }
```

**Focus ring for the gamepad only.** `.btn:-godot-gamepad { outline: 3px solid #fff; outline-offset: 3px; }`

**Start with focus.** Without it a gamepad has nowhere to start:

```gdscript
func _ready() -> void:
	update_now()
	get_element_by_id("play").focus()
```

**A HUD that does not eat clicks.** Set the `HtmlView`'s `mouse_filter` to `Ignore` in the inspector or with
`mouse_filter = Control.MOUSE_FILTER_IGNORE`.

**Bigger text for everyone.** Scale the whole UI by changing one number: `html { font-size: 20px; }`, with sizes in `rem`.

**Fade a screen in.**

```css
@keyframes fade-in { from { opacity: 0; } to { opacity: 1; } }
.screen { animation: fade-in 0.3s ease-out both; }
```

**Tables and floats work, but flex and grid are usually shorter.** A score table is a `<table>`, or a grid with
`grid-template-columns: 4rem 1fr 7rem;` on each row. Something pushed to the right is a flex row with
`margin-left: auto` on the item that goes right, or a `float: right` if text should wrap around it.

## See also

- [HTML UI](HTML-UI)
- [HTML UI Scripting](HTML-UI-Scripting)
- [HTML UI CSS Support](HTML-UI-CSS-Support)
