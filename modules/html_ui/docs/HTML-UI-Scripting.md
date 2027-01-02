> **Coding agent?** Work from `HTML-UI-Agent-Guide.md` in this folder: its code, its CSS lists, and its API names are run against the engine by `tests/agent_guide/run.sh`. This page covers the same ground for people and is checked by hand; where they disagree, the guide wins.

How GDScript reads and changes an HTML UI: the `HtmlView`, the `HtmlElement` handles it gives you, and the events that
come back.

Names and behaviour follow the browser DOM where there is an equivalent, so DOM documentation answers most questions.
Method names are `snake_case`, as in the rest of Godot. The tables here are the everyday members; the class reference
(`HtmlView`, `HtmlElement`, `HtmlEvent`, `HtmlComponent`, `HtmlScreenStack`, `HtmlUITester`, and the rest) lists them all, with
units, defaults, and what happens on failure.

## HtmlView

`HtmlView` is a `Control`.

| Member | Meaning |
| --- | --- |
| `document: HtmlDocument` | The page. Set it in the inspector or from script |
| `stylesheets: Array[CssStyleSheet]` | Shared author stylesheets, applied before the ones the page links, so the page wins a tie. `add_stylesheet_string()` is what comes after |
| `user_agent_stylesheet: bool` | Default `true`: the built-in defaults (headings are bold, buttons look like buttons) |
| `focus_on_click: bool` | Default `true`: clicking a focusable element focuses it |
| `mouse_passthrough_empty: bool` | Default `true`: a point over nothing but a transparent root or body lets the mouse through to what is under the view, so a HUD does not block the game |
| `model` | The object the page's data bindings read ([Data binding](#data-binding)) |
| `notify_changed(path = "")`, `notify_list_changed(path)` | Tell the bindings that the data at a path changed, or that a list's entries came, went, or moved |
| `load_html_string(html, base_path = "")` | Load a page from a string. `base_path` is what relative links resolve against |
| `add_stylesheet_string(css)` | Add a stylesheet from a string |
| `clear_stylesheet_strings()` | Remove the ones added that way |
| `HtmlView.register_component(tag, html_path, script_path = "")` | Static. Register a component by hand, see [Components](#components) |
| `get_document_element()`, `get_body()` | The `<html>` and `<body>` elements |
| `get_element_by_id(id)` | An element, or `null` |
| `query_selector(selectors)` | The first match, or `null` |
| `query_selector_all(selectors)` | All matches, as `Array[HtmlElement]` |
| `create_element(tag)` | A new element, not yet in the page. Add it with `append_child()` |
| `element.get_computed_style(property)` | The resolved value as a string, as `getComputedStyle` gives it |
| `get_css_warnings()` | Every declaration, rule, or selector the engine dropped, with file, line, and reason. Look at it after each edit |
| `update_now()` | Run style and layout now instead of at the end of the frame |
| `focus_next_element(backward = false)` | Move focus like Tab (Shift+Tab with `true`) |
| `move_focus(direction)` | Move focus spatially: the nearest focusable element up, down, left or right (`HtmlView.DIR_UP`, ...) |
| `get_update_stats()` | Where the last update spent its time, in microseconds: `{sheets, style, layout, display_list, paint}` |
| `_dump_layout()` | A `Dictionary` of every box, for tests |
| signal `html_event(event)` | Every dispatched event, after it has gone through the page, unless it was stopped |

Style and layout run lazily: they happen once per frame, if something changed. Changing the page from script is cheap,
and ten changes in a frame cost one layout. The exception is anything that reads layout straight after a change, such as
`get_bounding_rect()`, `focus()`, or `scroll_into_view()` on an element you have only just created. Call
`update_now()` first.

```gdscript
extends HtmlView

func _ready() -> void:
	update_now()
	get_element_by_id("play").focus()
```

## HtmlElement

An `HtmlElement` is a small handle: the view, the element's id inside it, and a generation counter. It is not the
element itself, which has some consequences:

- You may keep a handle as long as you like. When the element is removed from the page the handle becomes invalid;
  `is_valid()` tells you. Calling other methods on an invalid handle prints an error and does nothing, it never crashes.
- Two handles for the same element are two different objects, so `a == b` is `false`. Compare something the elements
  share, such as an `id` or a `data-` attribute, or ask `a.matches("#save")`.
- Handles are `RefCounted`. Store them in variables, arrays, and dictionaries freely.

### Reading and writing

| Member | Meaning |
| --- | --- |
| `get_tag_name()`, `get_id()` | `"button"`, `"play"` |
| `get_attribute(name)`, `set_attribute(name, value)` | Attributes as strings. `get_attribute` returns `""` when missing |
| `has_attribute(name)`, `remove_attribute(name)` | |
| `add_class(c)`, `remove_class(c)`, `has_class(c)` | The class list |
| `toggle_class(c, force = null)` | Flip a class. Pass `true` or `false` to set it instead: `el.toggle_class("on", enabled)` |
| `text_content` | Property. All the text inside, as plain text. Setting it replaces the children with one text node |
| `inner_html` | Property. The element's contents as HTML. Setting it parses a fragment |
| `outer_html` | Read-only. The element and its contents |
| `set_style(property, value)` | An inline style: `el.set_style("width", "40%")`. An empty string removes it |
| `get_style(property)` | The inline value only |
| `get_computed_style(property)` | The resolved value, after the cascade |
| `get_bounding_rect()` | `Rect2` of the border box in the view's space |

Prefer classes to inline styles. A class keeps the look in the CSS file, where a designer (or you, tomorrow) will look
for it. Use `set_style` for values that are numbers from the game, such as a bar's width.

`text_content` never parses HTML, so it is the safe way to show a player's name or any text you did not write. Use
`inner_html` only with markup you built yourself.

### Tree

| Member | Meaning |
| --- | --- |
| `get_parent()` | |
| `get_children()` | `Array[HtmlElement]`, elements only |
| `get_first_child()`, `get_last_child()` | |
| `get_next_sibling()`, `get_previous_sibling()` | |
| `get_child_count()` | |
| `append_child(el)` | Add as the last child. An element already in the page is moved |
| `insert_before(el, reference)` | Add before another child |
| `remove()` | Take the element out of the page. It and its descendants become invalid |
| `query_selector(s)`, `query_selector_all(s)` | Search inside this element |
| `matches(s)`, `closest(s)` | Does it match; the nearest ancestor (or itself) that does |

```gdscript
# A grid of 24 slots, built from script.
var grid := get_element_by_id("grid")
for i in 24:
	var slot := create_element("div")
	slot.add_class("slot")
	slot.set_attribute("data-index", str(i))
	grid.append_child(slot)
```

To empty a container, set `inner_html = ""`. That drops the children and their listeners in one go.

### Focus and scrolling

| Member | Meaning |
| --- | --- |
| `focus()`, `blur()` | Move keyboard focus to the element, or away |
| `click()` | Dispatch a `click` as if the element were pressed |
| `scroll_into_view()` | Scroll every scrolling ancestor so the element is visible |

A `div` is not focusable by default. Give it `tabindex="0"` to put it in the Tab order and make it reachable by the
gamepad.

### Form controls

`input` (text, password, number, email, search, url, tel, checkbox, radio, range, button, submit, reset, date, time,
datetime-local, month, week, color and file), `textarea`, `select` (a drop-down, or a list box with `multiple` or `size`),
`datalist`, `progress`, and `meter` are drawn by the view and styled by CSS ([Forms](HTML-UI-CSS-Support#forms)). Text
fields have a caret, selection, clipboard (Ctrl+A, C, X, V), undo (Ctrl+Z, Ctrl+Y), the IME, and the virtual keyboard on
phones and the web. Constraint validation works as in a browser (`required`, `pattern`, `min`, `max`, `step`, the field's
type): `check_validity()` and `set_custom_validity()` are on the element, `:invalid` and `:user-invalid` match, and a form
with an invalid control is not submitted.

| Member | Meaning |
| --- | --- |
| `value` | The live value. A text field's text, a range's number, the value of a `select`'s chosen option. Setting it fires no events |
| `checked` | A checkbox or radio button. Checking a radio button unchecks the others with the same `name` in the same `form` |
| `get_selection_range()`, `set_selection_range(start, end)`, `get_selected_text()` | The selection of a text field |

A field's value also lives in the DOM (the `value` attribute, or a `textarea`'s text), so `:placeholder-shown`,
`input[value=""]` and `inner_html` see it. `input` fires on every edit and `change` when a field loses focus, or Enter is
pressed, with a different value. Enter in a text field clicks the form's submit button, or fires `submit` when it has no
button and only one field; call `prevent_default()` in a `submit` listener, as the page decides what submitting does.
Clicking a `label` focuses or clicks the control it names. A `select` opens a Godot `PopupMenu` under itself.

## HtmlEvent

An event is a `RefCounted` object passed to your handler.

| Member | Meaning |
| --- | --- |
| `type` | `"click"`, `"mouseover"`, `"keydown"`, ... |
| `target` | The element the event happened to (the deepest one under the pointer, for the mouse) |
| `current_target` | The element whose listener is running now. Use this, not `target`, in a handler on a container |
| `event_phase` | `1` capture, `2` at target, `3` bubble |
| `bubbles`, `cancelable`, `default_prevented` | |
| `stop_propagation()` | No further elements get the event |
| `stop_immediate_propagation()` | Also stop the other listeners on this element |
| `prevent_default()` | Cancel the built-in action (for example a link being followed) |
| `position` | `Vector2`: where a pointer event happened, in pixels from the view's top-left corner (the view's own local space, the same as `get_bounding_rect()`, with scrolling applied, so it is what `getBoundingClientRect()` and `clientX`/`clientY` give in a browser). Not the window's or the screen's |
| `button`, `buttons` | Mouse button that changed, and the buttons held |
| `key`, `code`, `keycode` | `key` is the DOM string (`"Enter"`, `"a"`), `code` is the physical key (`"KeyA"`), `keycode` is Godot's `Key` |
| `shift_key`, `ctrl_key`, `alt_key`, `meta_key` | Modifiers |
| `delta` | Wheel movement in pixels |
| `input_event` | The original Godot `InputEvent`, or `null` |

Event types: `click`, `dblclick`, `contextmenu`, `mousedown`, `mouseup`, `mousemove`, `mouseover`, `mouseout`,
`mouseenter`, `mouseleave`, `pointerdown`, `pointerup`, `pointermove`, `wheel`, `keydown`, `keyup`, `focus`, `blur`,
`focusin`, `focusout`, `input`, `change`, `submit`, `scroll`, `scrollend`, `toggle`, `transitionend` and `animationend`,
the drag events (`dragstart`, `dragover`, `drop`, ...), `cancel` and `close` of a `<dialog>`, and the game's own: `action`
for an `InputMap` action (`on:action.jump`), `holdstart`, `holdprogress`, `holdcomplete` and `holdcancel`, and the touch
gestures `-godot-swipe`, `-godot-pinch`, `-godot-rotate`, `-godot-long-press`, and `-godot-doubletap`. The class reference
of `HtmlEvent` has the whole list and the extra members each one carries.

## Handling events

There are three ways, and they combine.

### 1. The `on:<event>` attribute

Write the handler in the page and the method in the script:

```html
<button on:click="_on_play">Play</button>
<div class="slot" on:mouseover="_on_slot_hover" on:mouseout="_on_slot_leave"></div>
```

```gdscript
func _on_play() -> void:
	get_tree().change_scene_to_file("res://level_1.tscn")

func _on_slot_hover(event: HtmlEvent) -> void:
	print(event.current_target.get_attribute("data-index"))
```

The attribute works for every event type: `on:` followed by the type. A bare method name is looked for on the script of the
component whose template the element is in, then the script of the `HtmlView`, then the scene's owner, then the nearest
`HtmlElement.model`, then `HtmlView.model`. If none has it, you get a warning the first time the event fires. The method
may take the event or nothing.

The value is a method name or a call with arguments: `on:click="buy"`, `on:click="select(3)"`, `on:click="key($event.key)"`.
`$event` is the event, and inside a `bind:for` the row's own names (and `$index`) can be used: `on:click="select(item.id)"`.
The arguments are read when the event fires, and the event itself is passed last if the method has a parameter left for it,
so `func select(id)` and `func select(id, event)` both work. A receiver can be named: `on:click="gm.load_scene('menu')"`.

```html
<button on:click="_on_level(3)">Level 3</button>
```

```gdscript
func _on_level(level: int) -> void:
	print(level)
```

### 2. `add_event_listener`

For elements you create from script, or when you want to remove the listener later:

```gdscript
slot.add_event_listener("click", _on_slot_clicked.bind(i))   # called as _on_slot_clicked(event, i)
slot.remove_event_listener("click", callback)
```

The signature is `add_event_listener(type: String, callback: Callable, capture: bool = false)`. The callable receives the
event first, then anything you `bind()`. A callable that takes no arguments is called without the event.

Removing a listener needs the same `Callable` you added, and a `bind()` call makes a new one, so keep it in a variable if
you will remove it.

### 3. The `html_event` signal

`HtmlView.html_event` fires for every event after the page has handled it, unless something stopped it. It is the place
for a catch-all: sound effects on every click, logging, a debug overlay.

```gdscript
func _ready() -> void:
	html_event.connect(func(e: HtmlEvent) -> void:
		if e.type == "click" and e.target.closest("button"):
			$ClickSound.play())
```

## Capture and bubble

An event travels in three steps, as in a browser:

1. **Capture.** From the document down to the target's parent. Only listeners added with `capture = true` run.
2. **Target.** The element itself. Capture listeners run first, then the others, and the `on:` attribute counts as the
   first non-capture listener.
3. **Bubble.** From the target's parent back up to the document, for events whose `bubbles` is `true` (most are; `focus`,
   `blur`, `mouseenter`, and `mouseleave` are not).

That makes one listener on a container enough for a whole list, which is how to handle a hundred slots without a hundred
listeners:

```gdscript
func _ready() -> void:
	get_element_by_id("grid").add_event_listener("click", _on_grid_click)

func _on_grid_click(event: HtmlEvent) -> void:
	var slot := event.target.closest(".slot")   # the click may have landed on an icon inside the slot
	if slot:
		select(int(slot.get_attribute("data-index")))
```

Capture is for the rarer case of stepping in before the target sees the event, for example to block clicks while a
dialogue is open:

```gdscript
get_body().add_event_listener("click", func(e: HtmlEvent) -> void:
	if modal_open and not e.target.closest("#dialogue"):
		e.stop_propagation()
		e.prevent_default(), true)
```

Call `stop_propagation()` to keep an event from reaching the parents, `prevent_default()` to cancel the built-in action.

## Keyboard and gamepad

Keyboard events go to the focused element, or to `<body>` when nothing is focused. Enter and Space on a focused button
dispatch a `click`, so `on:click` handles the mouse, the keyboard, and a gamepad's accept button with one attribute. The
arrow keys and the D-pad move the focus between focusable elements (an arrow key scrolls instead where the page can
scroll), and the gamepad's bottom face button (A, Cross) activates the focused element.

Godot's own `ui_accept` and `ui_cancel` actions have no gamepad button in this engine, so a gamepad "Back" is yours to
add: test for `InputEventJoypadButton` with `JOY_BUTTON_B` in `_unhandled_input()`, as `screens/screen_base.gd` in the
`jam_ui` example does.

Spatial navigation, giving a screen a starting focus, handing focus to a neighbouring Control, and styling the focus ring
for a gamepad (`:-godot-gamepad`, `@media (input: gamepad)`) are described under
[Godot extensions](HTML-UI-CSS-Support#gamepad-navigation).

Handle Escape or a hotkey in the usual Godot way with `_unhandled_input()` on the script; the view does not consume keys
it has no use for.

## `<godot-slot>`

`<godot-slot name="minimap"></godot-slot>` reserves a box in the page for a normal Godot `Control`. Add the Control as a
**child of the `HtmlView`** and give it the same name as the slot (`name="minimap"` matches a node called `minimap`). The
view sizes it to the slot's content box and moves it with the page, including inside a scrolling container.

```html
<godot-slot name="minimap" class="minimap"></godot-slot>
```

```css
godot-slot { display: block; }
.minimap { width: 9rem; height: 9rem; border: 3px solid #36426e; border-radius: 50%; }
```

```
HtmlView
└─ minimap (TextureRect)
```

Things to know:

- The slot is an ordinary box. Style it like a `div`: size, margin, flex item, `display: none` to hide it. A hidden slot
  hides its Control.
- A child Control of the view that no slot names is hidden. The view lays out the page, so a stray child would draw at
  `(0, 0)` over it.
- The Control draws above the page, whatever the slot's `z-index`. Backgrounds and borders on the slot itself draw below it,
  which makes them a good frame. `border-radius` and `overflow` do not clip a Control.
- Use it for what HTML is bad at: a `SubViewportContainer` with a 3D preview, a `TextureRect` minimap, a `GraphEdit`, a
  video player, a custom `_draw()` control.

## Data binding

Instead of finding elements and writing `text_content`, give the view a `model` (an `Object`, `Resource`, `Dictionary`, or
`Array`) and bind the page to it, then announce what changed:

```html
<b>{{ gold }} gold</b>
<ul><template bind:for="item in items" bind:key="item.id"><li bind:class.rare="item.rare">{{ item.name }}</li></template></ul>
<button bind:attr.disabled="gold < price" on:click="buy">Buy</button>
```

```gdscript
extends HtmlView

var gold := 120
var price := 40
var items: Array[Dictionary] = []

func _init() -> void:
	model = self

func buy() -> void:
	gold -= price
	notify_changed("gold")             # the narrowest path that changed
```

`{{ expr }}` and `bind:text`, `bind:html`, `bind:attr.<name>`, `bind:class`, `bind:style.<property>`, `bind:if`, `bind:show`,
`bind:for` (always with a `bind:key`), `bind:value`, and `bind:checked` read the model. Expressions are Godot `Expression`s
and may only read. Nothing updates if you forget `notify_changed()`, and `notify_changed("")` runs every binding. When
entries of a list only came, went or moved, call `notify_list_changed("items")`, which costs the rows that changed and not
every binding of every row. The table of attributes, the costs, and the traps are in the
[Agent Guide](HTML-UI-Agent-Guide#bindings).

## Timers and the lifetime of a screen

When you leave a screen, its `HtmlView` is freed and every element handle from it becomes invalid. A
`get_tree().create_timer(1.0).timeout.connect(el.remove_class.bind("show"))` that fires after that prints an error. Make
the timer a child of the view (a `Timer` node) so it goes when the screen does, or check `el.is_valid()` first.

## Updating from game state

Keep the page a view of your game state, and update it when the state changes, not every frame:

```gdscript
func _on_health_changed(hp: int, max_hp: int) -> void:
	health_fill.set_style("width", "%d%%" % (100.0 * hp / max_hp))
	health_fill.toggle_class("low", hp * 100 <= max_hp * 30)
	health_text.text_content = "%d / %d" % [hp, max_hp]
```

Data bindings follow the same rule: call `notify_changed()` when the model changes, but not from something a binding
reads. A method used by `bind:if="shown() and n >= 0"` that calls `notify_changed("n")` marks its own binding dirty on every
evaluation, which is a cycle. An update stops after 64 passes and drops the rest of that update, and the first binding still
waiting is reported once in the log and the view's console, with the binding, the page file and line, and the element path. A
method that changes another value once and announces it is not a cycle, and still updates what reads it.

Cache the elements you update often in variables (in `_ready()`) instead of calling `query_selector` each time. A CSS
`transition` on the `width` makes the bar slide without any tween code.

## Components

A component is a piece of UI you write once and use as its own tag: `<inventory-slot count="3">`. It is a `.html` file
(the template, with a `<style>` block) and, if it needs code, a script with the same name beside it. Put both in
`res://components/` and every `<name>.html` there whose name has a hyphen is registered as `<name>`, in every `HtmlView`.
The tag needs the hyphen so it can never clash with a standard element. Change the folder in the project setting
`html_ui/components/folder`, or register by hand:

```gdscript
HtmlView.register_component("inventory-slot", "res://ui/slot.html")  # script: res://ui/slot.gd or slot.gdb if it exists
```

When the page contains the tag, the template is put inside the element. There is no shadow DOM: the template's elements
are ordinary children of the element, so `query_selector` and CSS selectors from the page see them.

```html
<!-- res://components/inventory-slot.html -->
<style>
	:host { display: flex; border: 2px solid #345; }
	.icon { width: 2rem; height: 2rem; }
	.count { font-weight: bold; }
</style>
<span class="icon"></span>
<span class="count"></span>
<slot></slot>
```

```html
<inventory-slot count="3">Health potion</inventory-slot>
```

**Slots.** The element's own children move into the template's `<slot>`. A plain `<slot>` takes everything without a
`slot` attribute; `<slot name="tip">` takes the children marked `slot="tip"`. Content inside a `<slot>` in the template
is the fallback, shown when nothing was assigned. A child that no slot wants is removed. The moved children are the same
elements as before, so ids, handles, and listeners stay valid.

**Scoped styles.** The component's `<style>` only applies inside its own instances, so `.icon` here does not touch an
`.icon` elsewhere on the page. `:host` is the component element itself, and `:host(.big)` or `:host(:hover)` narrows
it. A custom element is `display: inline` by default, so most components start with `:host { display: block }` or
`flex`. Rules in the page win ties against the component's rules, which lets a screen restyle a component. Content you put
into a slot sits inside the element and can be reached by the component's selectors. `@keyframes` names are global.

**The script.** One instance of `name.gd` is made for each element. It can extend `RefCounted` or `HtmlComponent`, which
adds a `host` property (do not declare `var host` yourself in a script that extends `HtmlComponent`: that is a parse error
and the component loses its script). All three methods are optional:

```gdscript
extends HtmlComponent

func _ready(el: HtmlElement) -> void:
	# Called once the template and the slotted children are in place. Nested components are ready first.
	el.query_selector(".count").text_content = el.get_attribute("count")

func _attribute_changed(name: String, old_value: String, new_value: String) -> void:
	# After set_attribute() or remove_attribute() on the element. The old value is "" if it was absent.
	if name == "count":
		host.query_selector(".count").text_content = new_value

func _removed() -> void:
	pass  # the element was removed or the page replaced

func _on_pick(event: HtmlEvent) -> void:
	pass  # reachable from the template as on:click="_on_pick"
```

`on:click="_on_pick"` on an element of the template calls the component's script first, and only if it has no such method
the screen's script, as for any page. Children you slotted in come from the page, so their `on:` handlers go to the
screen's script. `element.get_component()` returns the script instance of an element (or `null`). Only
`set_attribute()` and `remove_attribute()` report attribute changes: changing `class` through `add_class()` does not.

**From script.** Components expand when the element joins the page, so this works the way you would hope:

```gdscript
var slot := create_element("inventory-slot")
slot.set_attribute("count", "3")  # set the attributes first: _ready sees them
$Grid.append_child(slot)           # expands here, _ready runs
```

Setting `inner_html` on a component element replaces what the template put there. Component scripts run in a game, and in
the editor only when they are `@tool`. In an export, make sure the `.html`, `.gd`, and `.css` files of your components are
included (export all resources, or add the folder to the include filters), because nothing references them by path.

## See also

- [HTML UI](HTML-UI)
- [HTML UI CSS Support](HTML-UI-CSS-Support)
- [HTML UI Jam Cheatsheet](HTML-UI-Jam-Cheatsheet)
- [UI events](https://developer.mozilla.org/en-US/docs/Web/API/Event) (MDN), for the DOM behaviour these classes follow
