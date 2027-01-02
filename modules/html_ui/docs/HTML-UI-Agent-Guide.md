# HTML UI: agent guide

For coding agents building or changing game UI with `modules/html_ui` (`HtmlView` and friends). It is complete enough to work from without
the human docs. Every code block that names a `res://` file, every CSS list in section 5 and every API name in section 9 is run against the
engine by `modules/html_ui/tests/agent_guide/run.sh`. Working on the module's own C++? Read `modules/html_ui/DESIGN.md` instead.

When sources disagree, trust them in this order: the engine itself (section 2), `doc_classes/*.xml`, `style/properties.json`, this guide, the
wiki, and the other files in this folder. Those human docs were brought up to date against the engine on 23 December 2026 (task 645) and are
checked by hand, not by a test, so a claim in them that this guide contradicts is the one to doubt.

## 1. The model in ten lines

1. `HtmlView` is a `Control`. It parses HTML, runs the real CSS cascade and layout natively, and paints canvas items. No browser, no
   JavaScript: behaviour is GDScript. `<script>` does not run.
2. Write standard modern HTML and CSS as you would for current Chrome, minus the list in section 5. Layout is held to Chrome within 0.5 px.
3. 1 CSS px is 1 px of the view. `vw`, `vh`, and `@media` read the **view's** size, not the window's. `rem` is 16 px.
4. `.html` loads as `HtmlDocument`, `.css` as `CssStyleSheet`; both hot reload. `<link href>` and `url()` are relative to the file that
   names them, or `res://`.
5. State flows one way: game data in `view.model`, shown by `bind:*` and `{{ }}`, announced with `notify_changed("path")`, or by the model itself when it is an `@observable` `HtmlModel` (no call at all).
6. Input flows back through `on:<event>="method(args)"`.
7. Changes are lazy: any number of writes in a frame cost one style, layout and paint pass, and only over what changed.
8. Reusable markup is a component: `res://components/<a-name>.html` plus an optional `.gd` of the same name.
9. Several screens are an `HtmlScreenStack`, one `HtmlView` each.
10. Anything wrong in the CSS is dropped, as in a browser, and is listed by `get_css_warnings()`. **Always look at it** (section 2).

**Pick the right tool**

| Need | Use | Not |
| --- | --- | --- |
| Show data that changes | `bind:*` and `{{ }}` with a model | finding elements and writing `text_content` |
| A list | `<template bind:for bind:key>` | building rows with `create_element()` or `inner_html` |
| Hover, press, focus looks; enter and leave | CSS states, `transition`, `@starting-style` | signals and Tweens |
| Something flies to a place, hops, or stays on a world node | `translate_to()`, `play_effect()`, `follow()` | a script that moves it every frame |
| A one-off scripted animation | `element.animate()`, or a Tween on `"css:opacity"` | writing `set_style()` in `_process()` |
| Tooltip, dropdown, any popup | `popover` with anchor positioning; `title` for a plain tooltip | `z-index` and hand-placed boxes |
| Tabs | `role=tablist` / `tab` / `tabpanel`: the engine does keys, pad, `aria-selected`, and `hidden` (section 7) | click handlers that flip `aria-selected` and `hidden` |
| Split panes (resizable divider) | a focusable `role=separator` between two flex children (section 7) | mouse handlers that set widths |
| Menu bar, menu, submenus, check, and radio items | `role=menubar` / `menu` / `menuitem*` with `popovertarget` (section 7) | arrow-key handlers and popover juggling |
| A tree, with columns, check boxes, editing, sorting | the kit's `<ui-tree>` (section 7), on a virtual list | rows built by hand for every node |
| Confirm box | `<dialog>` with `show_modal()` | an overlay `<div>` |
| Menu, then settings, then back | `HtmlScreenStack` | `visible` on several views |
| Buttons shown as key or pad glyphs | `<godot-input action="jump">` | images and device checks |
| A Godot Control or 3D view in the page | `<godot-slot name="x">` and a child Control named `x` | positioning it by script |
| A graph, meter, or minimap drawn in the page | `element.on_draw(func(d): d.draw_arc(...))`, then `queue_redraw()` (section 7) | a `<godot-slot>` Control that draws, or a `<canvas>` you repaint |
| A page in the 3D world | `HtmlView3D` | a SubViewport of your own |
| Whole ready-made game screens | the UI kit: Project > Tools > Add UI Kit..., source `modules/html_ui/kits/game_ui`. Twelve screens: main menu, pause, settings, HUD, inventory, dialogue, shop, loading, save slots, credits, game over, leaderboard. Its pages are written the way this guide says (the script is the model, `bind:` and `on:` everywhere, no `inner_html`), so read one before writing the same kind of screen | starting from nothing |
| A conversation (a `.talk` file) on screen | one of the kit's six dialogue templates (section 7, "Dialogue templates") | a box of your own bound by hand |

## 2. The loop: write, check, test, look

Do not judge a page by reading it. Run the page check after every edit. It is one command, needs nothing added to the project and no window:

```bash
godot --headless --path <project> --html-check                       # every .html and .css file of the project
godot --headless --path <project> --html-check res://ui/shop.html --size=1280x720 --size=1920x1080 --check-locale=de
```

It reads each file the way the editor's Problems do (syntax errors, a file that is not there, a handler, component, id, or variable nothing
declares; a handler that is nowhere gets the nearest method's name: `Did you mean 'buy_item'?`), then loads every page that is not a component's template at each `--size` (default 1280x720) and `--check-locale`, and says what the
view says: CSS the engine drops, what the console holds (a style sheet that is missing, a component that does not load, a refused file), text that
does not fit its box, accessibility errors. Each finding is one line, `res://ui/shop.html:12:5: error: ...`, with the page, the line, and what to do.

- **Exit code**: 0 clean, 1 when there is an error (`--strict`: or a warning) or the command line is wrong (that message is on standard error). CI can run it as it is.
- **Options**: `--json` (machine-readable: `files`, `errors`, `warnings`, and a `problems` list of `file` `line` `column` `severity` `code` `message`),
  `--static` (read the files only, load no page), `--all` (the Problems' information and hints too), `--budget-elements=<n>`, and
  `--budget-draw-ops=<n>` (fail a page that is over; the numbers are `get_update_stats()`'s `elements` and `display_ops`).
- **Paths** are `res://` paths or file system paths; a folder is read through. Bindings are read from the page's own `html-sample-model` block.
- **A page is checked on its own**: the check loads it bare, with no `view.stylesheets`, no stack sheets and no project theme, so a page that gets its look from script
  reads as unstyled (contrast and target errors everywhere). Put `<link rel="stylesheet" href="...">` for the sheets it needs in the page itself, as the kit's
  and the examples' pages do. Translucent backgrounds are measured over white, the worst case, so text over a scrim needs a scrim dark enough to pass over white (or
  its own solid background); a bound method call (`bind:text="name()"`) is a warning because the sample model has no methods, so bind a variable.
- **What the overflow finder skips**: text that nobody sees (`visibility: hidden`, the inside of a `<select>`) and text in a box that scrolls (`overflow: auto` or
  `scroll`); a box with `overflow: hidden` and text longer than it is still reported. A component's `:host` rules are not reported as invalid selectors in a component's own file.
- **What to read next**: a `page.css-dropped` line is a declaration the engine ignored: `element.get_matched_declarations()` and section 5 say why. A
  `page.console` line carries its own next step. A `page.text-overflow` line is the layout: `view._dump_layout()` and `find_text_overflows()` (section 8).

The same messages are printed by the running game, in the same shape (`HtmlView: res://ui/shop.html:12:5: <link href="theme.css">: the style
sheet 'res://ui/theme.css' does not exist, so the page is drawn without it. Check the href: ...`), once each however often they repeat, and the
view's console (`get_console()`, the DevTools Console) counts the repeats. `view.get_css_warnings()` lists the dropped CSS, and a `<link>` to a
style sheet that is not there, with `file`, `line`, `column`, `kind`, and `message`.

A script call that cannot do what it was asked says so the same way (once, with what was probably meant), and does what it always did
otherwise: `set_style("backgroundColor", "red")` (not a property: `'background-color'`) or `set_style("width", "10")` (a length needs a unit)
changes nothing, prints a warning, and is listed by `get_css_warnings()` with `"source": "script"` and line 0; a write (`set_attribute()`,
`add_class()`, `set_style()`, ...) on an `HtmlElement` that is gone prints one warning per method (check `is_valid()` first);
`add_event_listener("clck", ...)` and a misspelt key of the options of `push()` or `replace()` (`hide_bellow`) are named. A warning is the
whole of the change: nothing is thrown, and a custom event name with a dash (`inventory-full`) or no near neighbour is never remarked on.

Then, in order of cost:

- **Behaviour**: an `HtmlUITester` script (section 8), also headless. It owns the clock, so waiting for an animation takes no real time.
- **Why does it look like this**: `el.get_matched_declarations()` (every rule, with `overridden`), `el.get_computed_style("width")`,
  `el.get_bounding_rect()`, `view._dump_layout()`, `view.get_element_at_point(p)`.
- **Pictures**: `HtmlUITester.capture()` needs a window: `xvfb-run -a godot --path <project> -s <script>` (no `--headless`).
- **A page in every state** (the editor's **HTML Gallery** dock, `HtmlUIGallery`): each page of a folder alone in rest, hover, focus, pressed,
  disabled and pad focus, in each style sheet of `styles/`, theme variant, colour scheme and text scale, with a golden picture for each cell
  (section 8). A component shows by a `<tag>.sample.html` page next to its template; the page's `html-sample-model` block feeds its bindings.
- **Every case side by side, live** (the UI screen's **Matrix** button, Ctrl+Alt+X): the open page in up to 12 cells, each an `HtmlView` with
  its own size, safe area (TV safe zone, notch), theme, contrast, language (project locale, long or right-to-left pseudo-locale), text scale,
  reduced motion, forced state of the selected element and input prompts. It saves no pictures; the gallery does that.
- **A running game** (elements, console, pictures): the DevTools listener of a game run from the editor (editor setting
  `network/html_ui_devtools/enable`, port 9333; section 4 lists what it answers) speaks the Chrome DevTools Protocol, so Chrome's own DevTools
  (`chrome://inspect`, configure `localhost:9333`) and any client that opens a page's `/devtools/page/<id>` from `/json/list` work, such as the
  raw client of `tests/cdp_devtools/cdp_client.mjs`. There is no JavaScript in a page: `Runtime.evaluate` takes a few DOM queries, and in a game
  Godot expressions (`model.gold * 2`, `$0.text_content`).
  **Attaching an MCP server** (a stock `chrome-devtools-mcp`, measured with 1.17.0, or any Puppeteer client): point it at the listener's
  browser URL, which has the browser-level endpoint (`webSocketDebuggerUrl` in `/json/version`, `/devtools/browser/<id>`, the Target domain
  with flattened sessions, discovery events, and auto-attach). With the listener on (the game run from the editor, setting
  `network/html_ui_devtools/enable`), add the server to the agent's MCP configuration:
  `{"mcpServers": {"godot-ui": {"command": "npx", "args": ["-y", "chrome-devtools-mcp@latest", "--browserUrl", "http://127.0.0.1:9333"]}}}`
  (Claude Code: `claude mcp add godot-ui -- npx -y chrome-devtools-mcp@latest --browserUrl http://127.0.0.1:9333`). Its `list_pages`
  lists the UI screen's page and the game's views; `take_snapshot` (the accessibility tree), `list_console_messages`, `take_screenshot`
  and the DOM, CSS, and input tools work on them. **`evaluate_script` is an error that says a page runs no JavaScript** (it sends a JavaScript
  function): read the page with `take_snapshot`, or in a game send a Godot expression through `Runtime.evaluate` from a raw client.
  `new_page` and `close_page` are refused too: the listener serves the pages that are open and opens no others. The listener is on 127.0.0.1
  only and refuses a request with a foreign Host or Origin, so an MCP server on the same PC is what can attach.
  `tests/cdp_devtools/mcp_test.mjs` runs this path against the real server.
- **Format**: `godot --headless --html-format <paths>` formats `.html` and `.css`. `--html-language-server` is an LSP server on stdio.
- **The dialect as data** (every Godot-only element, attribute, property and pseudo-class, plus the project's components):
  `godot --headless --no-header --path <project> --html-ui-web-types -` prints JSON. Use it rather than guess a `-godot-*` name.

Headless traps: the root window is 64x64, so set `root.size` or the view's `size` yourself. A script error in a `-s` script leaves the
process running, so always pass `--quit-after`. New fonts, images, and `class_name` scripts need one `--headless --import` first; `.html`
and `.css` do not.

## 3. A complete screen to copy

Page: structure and bindings only. The `html-sample-model` block feeds the editor preview and `--html-check`; the game ignores it.

```html res://ui/shop.html
<!DOCTYPE html>
<html lang="en">
<head>
	<link rel="stylesheet" href="shop.css">
	<script type="application/json" id="html-sample-model">
	{ "gold": 120, "selected": 1, "affordable": true, "items": [ { "id": 1, "name": "Lantern", "price": 40, "stock": 0.5, "rarity": "rare" } ] }
	</script>
</head>
<body>
	<main class="panel">
		<header><h1>Shop</h1><b id="gold">{{ gold }} gold</b></header>
		<ul class="grid">
			<template bind:for="item in items" bind:key="item.id">
				<li><button class="slot" bind:class="item.rarity" bind:class.selected="item.id == selected" on:click="select(item.id)">
					<span class="name">{{ item.name }}</span>
					<span class="price">{{ item.price }}</span>
					<ui-bar bind:attr.value="item.stock"></ui-bar>
				</button></li>
			</template>
		</ul>
		<p bind:if="items.is_empty()">Sold out.</p>
		<footer>
			<button id="buy" bind:attr.disabled="not affordable" on:click="buy"><godot-input action="ui_accept"></godot-input> Buy</button>
			<button id="leave" on:click="leave">Leave</button>
		</footer>
	</main>
	<dialog id="sure" aria-label="Leave the shop?">
		<p>Leave the shop?</p>
		<button id="yes" on:click="leave_now">Leave</button>
		<button autofocus on:click="stay">Stay</button>
	</dialog>
</body>
</html>
```

```css res://ui/shop.css
:root { --accent: #ffb02e; --line: #3a4358; color-scheme: dark; font: 16px/1.4 sans-serif; color: #eaf0ff; }
html, body { height: 100%; margin: 0; }
body { display: grid; place-items: center; }
button { min-height: 44px; border: 1px solid var(--line); border-radius: 8px; background: #1b2130; color: inherit; font: inherit; }
button:hover { border-color: var(--accent); }
button:focus-visible, button:-godot-gamepad { outline: 3px solid var(--accent); outline-offset: 2px; }
button:disabled { opacity: 0.5; }
.panel { width: 560px; padding: 20px; border: 1px solid var(--line); border-radius: 12px; background: #12161f; }
header, footer { display: flex; justify-content: space-between; align-items: center; gap: 12px; }
/* Fixed px sizes: a change inside a slot is laid out inside the slot alone. */
.grid { display: grid; grid-template-columns: repeat(4, 128px); gap: 12px; padding: 0; list-style: none; }
.slot { width: 128px; height: 112px; display: flex; flex-direction: column; justify-content: space-between; padding: 8px; transition: scale 0.12s; }
.slot:active { scale: 0.97; }
.slot.rare { border-color: #6aa8ff; }
.slot.selected { background: #2a3350; }
dialog { border: 1px solid var(--line); border-radius: 12px; background: #12161f; color: inherit; transition: opacity 0.15s, display 0.15s allow-discrete, overlay 0.15s allow-discrete; }
dialog:not([open]) { opacity: 0; }
@starting-style { dialog[open] { opacity: 0; } }
dialog::backdrop { background: rgb(0 0 0 / 0.6); }
```

A transition starts on any restyle, as in Chrome, including the whole-page ones: swapping or editing a style sheet (a theme change), a window
resize that flips an `@media` rule or a `vw` value, `register_property()`. A theme swap can fade, and a panel can ease on a resize. The first style of a
page starts none, and neither does a restyle that changes nothing.

Editing a style sheet is not a new page. A `CssStyleSheet.source` that changes, the text of a `<style>` element, and a theme value set at
runtime (`ThemeDB.set_style_variable()`, a Theme's variable override) parse only the sheet that changed and restyle only the elements the changed rules
can reach: the rules at the front and at the back of the sheet that are the same text are the same, and the elements the ones between match (old
rules and new) restyle, with what they pass on to their children. A custom property that moved restyles only the elements that read that name with `var()`,
and a value no rule or markup of the page names costs the root. The elements below that read no custom property stay on the styles they shared (one copy per distinct style, not one per element), and an element that declares nothing different from what it inherits holds its parent's map of custom properties, not its own. An element that declares a custom property holds only what it adds or changes, over a reference to its parent's map (a chain of at most six, then a flat copy), so a hundred theme variables are held once and not once per element that declares one. A subtree in which no element reads the changed name (no `var()` of it, no custom property declared, no `::before` or `::after`, none animating; a `--shader-*` name is always walked all the way down, its uniforms are read without a `var()`) is not visited at all: the walk is the cost of the elements down to the readers, not of the whole page, and an element below it that is looked at later (a class, a child added) is given the map it should have on the way down. `getComputedStyle()` of a name starting `--` is right for every element either way. The whole page restyles, as before, when the edit adds, removes, or moves a sheet
(a new `<style>`, `add_stylesheet_string()`, another `<link>`), when a rule that changed is an at-rule (`@media`, `@keyframes`, `@font-face`, `@layer`,
`@container`...) or has rules nested in it, when it styles a `::-webkit-scrollbar` part, when more than 256 rules differ, or when a sheet was edited twice
between two updates. Put the rules a script will change at run time in a sheet of their own, outside `@media`, and the edit stays small. `get_update_stats()`
says which it was: `sheet_edits` (an edit took the short way, `sheet_edit_marked` elements marked), `sheet_rebuilds` (the whole job), and `font_faces_kept`
(the sheets were handed over again but the `@font-face` rules said nothing new, so no face was registered again and the page was not measured again for it).

A `<style>` or `<link>` that script adds or removes (`inner_html`, `insert_adjacent_html()`, `append_child()`, at any depth, or `remove()`) applies at the
next update, and so does one a component's `_ready` makes while the page is still loading.

Script: change data, announce the narrowest path. No element lookups except to open the dialog.

```gdscript res://ui/shop.gd
extends HtmlView

signal left_shop

var gold := 120
var selected := -1
var affordable := false
var items: Array[Dictionary] = [
	{"id": 1, "name": "Lantern", "price": 40, "stock": 1.0, "rarity": "rare"},
	{"id": 2, "name": "Rope", "price": 15, "stock": 0.5, "rarity": "common"},
]


func _init() -> void:
	document = preload("res://ui/shop.html")
	model = self


func select(id: int) -> void:
	selected = id
	notify_changed("selected")
	_update_affordable()


func buy() -> void:
	var i := _index(selected)
	gold -= items[i].price
	items[i].stock -= 0.5
	notify_changed("gold")
	if items[i].stock <= 0.0:
		items.remove_at(i)
		notify_list_changed("items")  # entries came or went, none changed in place: costs the one row, not the list
	else:
		notify_changed("items[%d].stock" % i)  # one field of one row
	_update_affordable()


func leave() -> void:
	get_element_by_id("sure").show_modal()


func stay() -> void:
	get_element_by_id("sure").close()


func leave_now() -> void:
	stay()
	left_shop.emit()


# A derived value is a plain property with its own path. A binding may call a method instead, but then it runs on every notify_changed().
func _update_affordable() -> void:
	var i := _index(selected)
	affordable = i >= 0 and items[i].price <= gold
	notify_changed("affordable")


func _index(id: int) -> int:
	return items.find_custom(func(item: Dictionary) -> bool: return item.id == id)
```

Component: the tag is the file name, which needs a hyphen. Inside its template, bindings and handlers use the component's script.

```html res://components/ui-bar.html
<style>
	:host { display: block; height: 6px; border-radius: 3px; overflow: hidden; background: #0008; }
	.fill { height: 100%; background: #62d26f; transform-origin: 0 0; transition: transform 0.2s; }
</style>
<div class="fill" bind:style.transform="scale_x()"></div>
```

```gdscript res://components/ui-bar.gd
extends HtmlComponent
# The base class already has `host` (the element): declaring it again is a parse error and the component loses its script.
@export var value := 0.0  # set by <ui-bar value="0.5">, as a float, before _ready


func _attribute_changed(name: String, _old: String, _new: String) -> void:
	if name == "value":  # `value` already holds the new number
		host.notify_changed("")


func scale_x() -> String:
	return "scaleX(%f)" % value
```

**Component properties.** A component script's exported variables (`@export var max_hp := 3`, C# `[Export]`) are its properties: the host's attribute of
the same name sets them, converted to the variable's type, before `_ready`, and again whenever the attribute is set, changed, or removed.
A plain `var` is not reachable from the page.

- The attribute is the variable's name in kebab-case: `max_hp` is `max-hp` (`max_hp="..."` and any capitals work too; a C# `MaxHp` is `max-hp`).
- Removing the attribute puts back the value the variable had before the attribute first set it (its default).
- `int` (`"3"`), `float` (`"0.5"`), `bool` (`"true"`, `"false"`, `"1"`, `"0"`, `"yes"`, `"no"`, `"on"`, `"off"`, or the attribute with no value: `<ui-x disabled>`),
  `String`, `StringName`, `NodePath`, `Color` (any CSS colour: `#rrggbb`, `rgb()`, `tomato`), an enum **by name** (`mode="big"`, case and `-`/`_`
  do not matter; its number also works), `Vector2`/`Vector3`/`Vector4`/`Rect2`, and their `i` forms as numbers separated by spaces or commas
  (`offset="3 4.5"`), `Array`, `Dictionary`, and the packed arrays as JSON (`items="[1, 2, 3]"`), a `Resource` as its `res://` path (not in a sandboxed view), an untyped variable as the text.
- A value that does not fit is one console problem at the attribute (`res://ui/menu.html:12:9 <ui-bar max-hp="lots">: "lots" is not an int, which 'max_hp' is. It keeps its default. Write a whole number...`)
  and the variable keeps what it had. Nothing crashes.
- `_attribute_changed(name, old, new)` still runs for every attribute, the exported ones too, **after** the variable is updated, so a
  component written the old way (reading `host.get_attribute()` by hand) keeps working, and one can drop its parsing without dropping its hook.
- Plain attributes are applied before `_ready`. `bind:attr.<name>` values arrive when the binding first runs, which is after `_ready`: do the
  work that depends on them in a `set(value)` block of the variable or in `_attribute_changed`.
- `bind:attr.<name>="expr"` on a component passes the **real value** to the exported variable: an Array, a Dictionary, a Resource, an Object, not
  their text (`<ui-list bind:attr.items="inventory.items" bind:attr.icon="item.icon"></ui-list>`). An Array, Dictionary, or Object is not written to
  the attribute at all, and `_attribute_changed` is called with the name and two empty strings. An int bound to a `String` variable becomes its
  text, a text bound to an `int` variable is parsed like an attribute, and a value of the wrong type is a console problem. `null` puts back the default
  (for an Object variable it is `null`).
- The designer's Inspector lists the selected component's exports under the element's id and classes, each with the editor of its type (a number, a
  checkbox, a colour picker, an enum dropdown), and writes the attribute into the page. The language server completes `max-hp` (with its type) on the
  component's tag, and `bind:attr.` offers the same names; hover shows the type and the default. An export of an Object type is not listed in the Inspector
  (text cannot carry it): pass it with `bind:attr.`.

In a scene, the node is `type="HtmlView"` with `document` set and full-rect anchors. From code: `add_child(view)` and
`view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)`.

## 4. The dialect

### Handlers

`on:<any event>="name"`, or a call: `on:click="select(item.id)"`, `on:click="remove_at($index)"`, `on:keydown="key($event.key)"`.

- Arguments are expressions read when the event fires: literals, row variables, `$index`, `$item`, `$event`, model names.
- The `HtmlEvent` is passed last if the method has a parameter left that can take it. `func select(id)` and `func select(id, event)` both work.
- A bare method is looked for on: the component's script (inside its template), the view's script, the scene's owner, the nearest
  `HtmlElement.model`, then `HtmlView.model`.
- A bare name that nothing has as written is tried again in PascalCase, so `on:click="select_item"` finds a C# method `SelectItem`
  (the name as written always wins; a named receiver is not renamed).
- A receiver can be named: `on:click="gm.load_scene('menu')"` where `gm` is a model member, autoload, or engine singleton;
  `%UniqueNode.method()` also works.
- A bare method that no receiver has is told at load, not at the first click (debug builds, so an editor run and a debug export; a release export does
  not look): once per `on:` attribute, as `res://ui/shop.html:12:5: on:click="buy_itme": no such method 'buy_itme' ... Did you mean 'buy_item'?`, in the
  console too. It is checked at the end of the first update, and again when a model is set (`view.model`, `HtmlElement.model`), the view enters the tree
  (its scene owner is known) or the page loads again (a hot reload). It stays quiet, and says so only with `--verbose`, while nothing a handler could be on is
  set, and while a page with bindings is still waiting for its model, so a receiver given from script later is not a mistake. A handler that names its receiver
  (`gm.load_scene('menu')`) is read when the event fires, and a row or a component made after the first update is looked at when its handler first runs: there
  the old rule stands, and the engine prints the warning once per handler; the view's console (`get_console()` in C++, the DevTools Console in the editor) lists every failure of a handler (the event,
  the element, the handler, the reason, the script line), and a handler that works adds nothing. A listener whose object was freed is
  also printed once: remove listeners before freeing their object.
- The editor's UI screen has one command list (`modules/html_ui/editor/html_ui_editor_commands.cpp`, `HtmlUIEditor::build_commands()`): every
  toolbar button, designer tool, panel tab, element action, and Source command is one `EditorCommand` (id `html_ui/...`, name, group, default
  keys, the contexts the keys work in, an enabled check that returns the reason when it cannot run, a callback). `HtmlUICommands` turns the
  list into the rebindable shortcuts (Editor Settings > Shortcuts > HTML UI), the command palette entries ("HTML UI" heading), and the
  right-click menus of the page and the element tree. Add an action there and nowhere else; `[HtmlUI][EditorTools][Commands]` fails when one
  has no shortcut, palette entry or callback, or shares a default key with another command or with one of Godot's. Keys are Ctrl+Alt+letter
  (Godot owns Alt+letter for docks); the full table is in the manual page "The UI main screen". Run the windowed check with
  `modules/html_ui/tests/editor_commands/run.sh`. A command only a menu needs (`EditorCommand::menu_only`, the "Add <tag> Inside
  Selection" rows, one per palette element) has no shortcut and no palette entry; one command that asks (`html_ui/add_element`) is the way in from the keys and the
  palette, so a list of near-identical rows never fills Editor Settings or the palette.
- The editor's first hour (task 648). **Create**: with no page open the UI screen has a "Create HTML Page..." button; `HtmlUIEditor::create_page(view, path)`
  writes a starter `.html` (it links a `.css` of the same name) and the `.css`, never over a file that is there, sets the selected `HtmlView`'s `document` in one undo step and
  opens the page. **Palette**: `PALETTE` in `html_ui_editor_plugin.cpp` is the one table of the element palette, the Add menus, and the Design tab; it has the form controls (check box
  in a `<label>`, slider, select, textarea), label, link, a `<dialog open>` (open so it can be designed; take `open` off for `show_modal()`) and a `<template bind:for>`. **Drops**: a file dragged
  from the FileSystem dock onto the page is `DesignerPatch::file_drop()`: an image becomes `<img src="res://..." alt="name">`, a component's `.html` its element with an empty attribute per prop, a `.css` a
  `<link rel="stylesheet">` in `<head>` (relative to the page, once); other files are no drop. The same files dropped on a row of the HTML dock's element tree go into that element (above or below a row: beside it). The overlay becomes a drop target for the length of such a drag, and the drop turns Design on. In the 2D
  editor a `.html` dropped on the viewport makes an `HtmlView` showing it (`CanvasItemEditorViewport::_create_html_node`, guarded by `ClassDB::class_exists("HtmlView")`). **Copy, Cut, Paste** (Ctrl+C, X, and V in the page and the
  tree, commands `copy_element`, `cut_element`, `paste_element`) keep the elements' text as written (`DesignerPatch::extract`, `paste`: a text patch, never a re-serialisation), here and on the system clipboard; Paste goes into the
  selected element when it can hold children, else after it, and after (not into) an element that is itself what is pasted. Tests: `tests/test_html_ui_first_hour.h`.
- The designer's presets, components, and tokens (task 649; `DESIGN.md` "Designer: layout presets, extract a component, the token editor"). **Layout presets**: the Design
  tab's "Pin to..." menu and `html_ui/layout_preset_0..15` pin the selection like Control's anchor presets (`DesignerGeometry::layout_preset`): position and insets (centring is both sides at 0 with auto margins and `fit-content` for an auto size, not a `translate`)
  for an absolute or block-child element (the parent is made `position: relative`), `align-self`, and auto margins for a flex item, `justify-self`/`align-self` for a grid item. "Make it a..." and
  `html_ui/container_preset_0..5` make the selection a row, column, centred box, or grid. They write through `DesignerPatch::plan_named()`: the element's rule, else a rule for its id or class, and
  an element with neither is given a class `<tag>-<n>` and a rule in the page's sheet, never a pile of style attributes (no sheet: the style attribute). **Extract component**: `html_ui/extract_component`
  (`ComponentExtract::make`, `HtmlUIEditor::extract_component(tag)`) writes `<tag>.html` (a `<link>` to the sheet, then the markup as written), `<tag>.css` (rules only the selection uses: moved out of
  a sheet only this page links, copied from one other pages link), `<tag>.gd` (a stub with a method for each `on:` handler) into the component folder (`html_ui/components/folder`), replaces the element
  with `<tag></tag>`, all as one undo step that undo reverses, files included (`_commit_step`'s `p_new_files`). **Tokens**: the Tokens tab lists the custom properties of `:root` and the theme
  variants of the linked sheets by kind (colour, size, font, other) with a picker, a number field, or a text field; an edit is a text patch of the one value (`DesignTokens::set_value`).
  Tests: `tests/test_html_ui_designer.h`, `test_html_ui_component_extract.h`, `test_html_ui_design_tokens.h`, and the steps of `tests/editor_commands`.
- The element tree is not on the UI screen: it is in the **HTML dock**, an `EditorDock` (`editor/html_ui_elements_dock.h`) in the lower left slot, below Scene, with FileSystem
  that holds the filter, the tree, its Delete, Duplicate, Up, and Down buttons and the Elements list. The screen builds what is inside it
  (`HtmlUIEditor::dom_tree`, `get_dom_tree()`), so selection, drag and drop, the right-click menu and the TREE keys are the screen's; Godot's
  dock system places, floats, closes, and remembers it (Editor > Editor Layout). A new tree action is a command in the table, never a handler of its own.
- The UI screen is the toolbar, the page and a status line, and nothing else: Source and the cascade are two docks of Godot's **bottom panel**
  (`editor/html_ui_bottom_docks.h`: `HtmlUISourceDock` "HTML Source" holding the code editor under a header with the file menu and the Edit,
  Search and Go To menus, over a find and replace bar, and
  `HtmlUIStylesDock` "HTML Styles" holding the `tabs` `TabContainer`: Styles, Computed, Layout, Changes, Events, Warnings, Animations, Design,
  Accessibility), each an `EditorDock` (default slot `DOCK_SLOT_BOTTOM`, all layouts) added by `HtmlUIEditorPlugin`, built by `HtmlUIEditor::_build_ui`
  like the elements dock. The page (`preview_scroll`) is the screen's only expanding child; there is no splitter, no beside-or-under choice and no
  panel width (`PreviewLayout` and the `panels_width` project metadata are gone). Use `show_source()`, `show_styles()`, `is_source_shown()`
  and `is_styles_shown()`, never `code_edit->set_visible()`: a dock is shown when its tab is the bottom panel's, or it floats, or sits in a side slot
  (`is_visible()`), and a screen with no dock manager (a doctest) keeps them as plain controls, shown. Commands that need a pane bring its dock up
  (`show_tab_of()`, the Show ... Panel commands, Show in Source, a rule's file:line link, Design); they never toggle one off. `html_ui/toggle_source`
  (Ctrl+Alt+S) shows or hides the Source tab; `html_ui/source_beside_preview` (Ctrl+Alt+B) floats the Source dock into a window beside the page and puts
  it back. Godot remembers the slot, the order, and the bottom panel's height in the editor layout, so the screen keeps nothing of its own. The bar's
  tools (`PickTool`, `DesignTool`, `MoveResizeTool`, `SnapTool`) are icon `Button`s in toggle mode with their key in the tooltip; a new tool is a
  command first, then an icon here. Windowed tests find the cascade with `get_tabs()` and the Source with `get_source_dock()`, not by walking the screen, and
  bring a pane up with `show_source()` or `show_styles()` first (a dock that is not the bottom panel's tab has no size, so a click on it misses); the bottom
  panel opens at the docks' 220 px minimum, so a test that reads the box model or clicks a swatch drags it taller (`split_offset` of the `SplitContainer`
  above the dock) or scrolls the control into the strip. A doctest that needs the code editor active (it analyses text only while in a tree) calls
  `editor->test_attach_docks()` after `add_child(editor)` and `test_detach_docks()` before it frees the screen, which frees the docks.
- **The Source view is the script editor's text tab** (`editor/html_source_editor.h`: `HtmlSourceEditor`, a `TextEditor` outside its
  container). The find and replace bar, Go to Line, zoom, the line commands (move, duplicate, delete, join), case conversion, bookmarks, the
  menus, the status bar with line and column, and the text editor settings all come from the script editor's classes, so a feature added there
  arrives here: add nothing of the kind to the dock. There is **one editor per file shown** (`HtmlUIEditor::_show_code_buffer()`), each with its
  own undo history, caret, and scroll; `code_edit` and `html_code_editor` point at the one shown, so never keep either across a file switch, and
  connect a new signal in `_connect_code_edit()`. The menus' `MenuButton` shortcuts are off (they would act on the text from anywhere in the
  window): a key pressed in the code goes to them through `_source_gui_input()`. A screen with no script editor (a doctest) has a plain
  `CodeEdit`. A file that is open and unsaved in a Script editor tab has its one unsaved copy there: the Source view writes into it and takes it
  up when it gets the focus. Test: `tests/html_source_editor/run.sh`.
- The selected element is shown in Godot's own **Inspector**, as a selected node is (`editor/html_ui_element_inspector.h`, `HtmlUIElementProperties`,
  an `Object` the screen keeps for its life and pushes with `EditorInterface::inspect_object(..., inspector_only)` in `_select_node`). Its
  properties are made from the selected element: `element/id` and `element/class`, `text/content` (only on an element that holds just text),
  the beginner's groups `text/`, `box/`, `layout/`, and `look/` (the `STYLE_SPECS` table in `html_ui_element_inspector.cpp`: a plain label, the
  computed property it reads, the style property it writes, and the editor kind: text, length with its unit, colour, enum dropdown, number) and
  `raw_attributes/<name>` for every other attribute plus an `_add` row. A style row shows the element's own `style` attribute when it says that
  property and the computed value otherwise; setting it writes one declaration into the `style` attribute (the Styles pane's `StylePatch`),
  an empty value takes it out (the revert arrow). The object is `_dont_undo_redo`: the Inspector sets the property and the screen's own
  `_commit_step` makes the one undo step, so outside-change handling is unchanged. The editors commit when Enter is pressed, a field is left, a
  dropdown is chosen, a slider is let go or a colour picker closes, never per keystroke. The screen's side is `html_ui_editor_inspector.cpp`
  (`HtmlUIElementHost`). The old Attributes tab is hidden (its controls remain); `html_ui/show_attributes` and Add Class... go to the Inspector.
  A new property is one row of `STYLE_SPECS`.
- The **Styles pane** (`editor/html_ui_styles_pane.h`, `HtmlUIStylesPane`) is built to work like the Elements > Styles pane of Chrome DevTools, and
  every edit is still a `style_op` the host turns into one `StylePatch` text patch and one undo step. Rows: `element.style` first, then every
  matching rule strongest first with its file:line link, the at-rules it sits in (`conditions` in the rule dictionary, from `CssRule::child_rules`
  of the parsed sheet: `@media (min-width: 640px)`, `@supports ...`, shown above the selector), overridden declarations struck through,
  `Inherited from div#outer.wrap` sections, a checkbox that comments a declaration out. A name or a value is edited in place: Enter commits, Esc
  puts back, **Tab** commits and moves name -> value -> the next declaration's name, after the last value of a rule it opens a blank declaration,
  **Shift+Tab** goes back; Up and Down step the number at the caret. Typing in a field opens the **suggestion list**
  (`editor/style_complete.h`, `StyleComplete::for_name` and `for_value`): it asks the language service (`lang_complete`) for the same words the Source
  view offers at that place (property names, a property's keywords, functions, `var(--name)` with the variable's value and a colour swatch), so the two
  cannot disagree; Up, Down and Page Up/Down move, Tab or Enter takes the selected word, Esc closes, Ctrl+Space opens it without typing. The list is a
  `PanelContainer` of the pane (not a window) that hangs under the field; the fields keep the focus. Colour swatches open the picker, `+ New rule` adds a
  rule for the element's selector, the filter box hides what does not match, and `:hov` holds `:hover`, `:active`, or `:focus` on the element. The
  pane is the Styles tab of the Styles dock in the bottom panel (task 733, A5), the rules on the left and the box model on the right of one `HSplitContainer`:
  rules are wide and short, the shape of the bottom panel, and the Inspector's column is left to the element's own properties. It is one self-contained
  widget (`set_sections()` in, `style_op` and `source_requested` out). The conditions are read for rules in `<style>` elements as for `.css` files. Not done: a `.cls` class toggler.
- Chrome DevTools can attach to the page open on the editor's UI screen and to every `HtmlView` of a game run from the editor (editor
  setting `network/html_ui_devtools/enable`, off by default, port 9333, `chrome://inspect`; not a one-shot
  command-line run such as `--import` or `--export-release`, which opens no listener; an exported game only as the next bullet says). In a game the
  entries are titled `Game: hud.html (/root/Main/Hud)`, scripts and handlers run, it answers while paused or stopped at a breakpoint,
  a style sheet rule edited there is also written to its file, and edits of elements, attributes, text, and `element.style` live in the
  game only. Besides the Elements, Styles and Console, its Accessibility pane, and
  "Show accessibility tree" show what a screen reader is told (roles, names, states), and the Sources and Application panels list the
  files the page loads with their sizes (a file that is missing or outside `html_ui/security/allowed_roots` is marked failed).
  For a game run from the editor Sources also lists the project's `.gd` and `.gdb` files: a breakpoint set there stops the game, the stop shows
  the stack and the scopes of each frame (objects, arrays, and `this` open in the Scope pane, Watch, and the Console use the selected frame), and
  resume, step over, step into, step out, and pause go to the editor's own debugger, so Godot's Debugger panel and Chrome show the same stop. Breakpoints
  can be conditional (a Godot expression of the frame's names) or logpoints, "Pause on exceptions" is Godot's ignore-errors switch, several games run at
  once each have their own stop, and a breakpoint set in Chrome goes from Godot when that DevTools closes (and shows in the script editor's gutter).
  Limits: no hover popover inside function bodies (Chrome reads the file as JavaScript), no colours of its own, no await stacks, and a local cannot be
  edited (a member can).
  The Elements panel's Event Listeners pane lists an element's `on:*` attributes (with the line of the page that writes them) and the
  listeners a script added (with the script and line of the method). The Properties pane and, in the Console, `$0.listeners`, `$0.bindings`, and `$0.pointer` (also on
  `$('selector')`) list the same, the `bind:*` attributes with what each reads now, and why a click at the element lands, bubbles or does
  not reach it (what covers it, `pointer-events: none`, `inert`, `disabled`, an `overflow` that cuts it). The preview (not a game) does not run handlers
  and binds the page's `html-sample-model`, so the values there are the sample's.
  The Console of a **game's** page reads the game (the preview does not run expressions): type a Godot `Expression` such as
  `model.gold * 2`, `view.get_element_by_id('gold').text_content`, `Stats.level` (an autoload), `Engine.get_frames_drawn()`, or
  `tree.current_scene.name`. The names are `view` (the page's `HtmlView`), `model` (its model), `tree`, `root`, `scene`, the autoloads, the
  engine singletons, and the global classes; `$0` to `$4` are the elements last selected in Elements, `$_` is the last result and
  `$('sel')` / `$$('sel')` work inside a longer expression. A result is shown as the value, or as an object that opens: an Object's
  script variables first, then its engine properties and the script's methods, and `[[script]]`, `[[class]]`, `[[parent]]`, and
  `[[children]]` as the internal rows; an Array and a Dictionary open to their entries, a `Vector2` to its components, and an
  `HtmlElement` is the element (a link into Elements). A freed object says it is freed. The one-line preview under the prompt and a live
  expression (the eye) run with const calls only and refuse a script's method (`model.add_gold(5)`), so typing never changes the game;
  Enter runs it as the game's own code would. Text that is not one Expression is run as statements (GDScript): `model.gold = 500`
  (the answer is the value assigned), `var n = 3` (a console variable, kept for the next inputs and listed by completion), a `for` loop,
  `await tree.create_timer(1).timeout` (the answer arrives when the signal does, after 10 seconds at most); the value of the last line is
  the answer, `$_` the last value, and `$0`..`$4`, `$('sel')`, and `$$('sel')` work as in an expression. A compile or run-time error is
  the red answer with its line. After an input that ran the page is told with `notify_changed()`, so it shows the new values. Enter adds a
  line when the text is cut short (an open bracket, a trailing operator, or the colon of a block). Double-click a value in an opened
  object to edit it: the typed text is evaluated and written to the property (a whole number to an `int`, a part of a `Vector2` back
  to its owner, a key added to a Dictionary). Typing `model.` completes the variables, the script's methods, and the engine's. When the
  game is stopped at a breakpoint the locals and members of its top frame are names too, and a member can be changed (a local is a
  copy). A `func` cannot be defined in the console, and an endless loop typed there freezes the game as it would in a script. What the game prints (`print()`, `push_warning()`, `push_error()`) is listed there too with the script and line of the
  call, from the moment the game starts; a game that prints in a flood shows at most 40 messages a frame and 300 a second, and the
  console says how many it left out.
  Its Animations panel lists the page's CSS animations and transitions (play, pause, seek, and slow them down); dragging the ends of an
  animation's bar writes `animation-duration` / `animation-delay` (or `transition-*`) into the style sheet that declares them, and the
  Styles pane lists the element's `@keyframes` rules, whose keyframe keys and declarations can be edited there (a list of animations,
  `animation: a 1s, b 2s`, is edited in the Styles pane, not by the bar).
  Its Performance panel records the preview: for each update the time of the style, layout, display list, and paint stages (what
  `get_update_stats()` reports), whether the layout was partial and what was painted; the Performance monitor shows the counters
  (layouts, style recalculations, nodes, time spent). "Show paint flashing" in the Rendering tab flashes the regions each update paints
  again. Nothing is measured until a panel asks, so an open DevTools that is not recording costs the page nothing.
  The toolbar's screencast button shows the page as a live picture of the view's own area (also inside a `CanvasLayer`, a `SubViewport`
  or under a scale), and clicks, hover, the wheel, and keys in it reach the page; the element picker works on it. It is read back
  asynchronously and encoded on a worker thread, one frame at a time until the frontend acknowledges it, and nothing is sent or read
  while the page is unchanged or no picture pane is open. A screenshot (`Page.captureScreenshot`) and the pane are refused with a
  message when the process draws nothing (headless, dummy renderer), the view is hidden or its window minimised, or a game is stopped at a
  breakpoint.
- **DevTools on a device** (a phone, a handheld, another PC; board task 655): the export option `html_ui/devtools/enable` of an export preset (**on by
  default** for a **debug** export; the export dialog warns while it is on; untick it to leave it out). A debug export with it
  carries a token, the editor of the project remembers it, and the game connects out to the editor's remote debugger (`--remote-debug
  tcp://<editor>:6007`, Deploy with Remote Debug, or a cable with `adb reverse tcp:6007 tcp:6007`; Debug > Remote Host stays on `127.0.0.1` for
  the cable). Turn the listener on in the editor (`network/html_ui_devtools/enable`), and the game's views appear in `chrome://inspect`
  as for a local run, once the game has proved it holds a token of this project (no token, no listing). Edit a rule in the Styles pane and the
  editor patches the project's .css or .html file; the device writes nothing. It needs a debug template built with `html_ui_device_devtools=yes`
  (the default), the layout overlays are not drawn on the device, and an export takes one client at a time. The remote debugger's
  connection is not encrypted: cable or a network you trust. Details: `DESIGN.md`, "DevTools on a device".
- **Source spans** (`html_ui/debug/keep_source_spans`, default `true`): where each element, text node, and attribute came from in the page's text, for
  DevTools' edits and the line number in binding warnings. `false` in a game that never opens a tool saves that memory per view (about 17 KB for a
  400 element page): warnings then name the file and element path with no line, and DevTools cannot edit the page's HTML file. The page behaves the same.
  Read when a view is made; the editor's own previews always keep them.
- **DevTools on a release export** (the same, for a build with no remote debugger; **off in every release export** until the preset says so): a
  release template cannot reach the editor's debugger, so the export option `html_ui/devtools/enable_in_release` (default **off**, with
  `html_ui/devtools/release_editor_address`, `host:port`, default `127.0.0.1:9334`) puts a token and that address in the pack
  (`res://.godot/html_ui_devtools.json`, marked as a release export's), and the game **connects out** to the address over one WebSocket and proves
  the token exactly as above. The editor listens for it only while **both** `network/html_ui_devtools/enable` and
  `network/html_ui_devtools/device_link_enable` are on (default off; `device_link_port` 9334, `device_link_bind_address` 127.0.0.1, `*` for every
  interface), one game at a time, and drops one that has not proved the token in ten seconds. Without the option the pack has no such file and the
  game reads that one name and does nothing else: no socket, no polling (a test runs the release template under `strace` and finds no internet
  socket). The game never listens; a wrong proof closes the connection and the fifth one stops it connecting at all; it retries every 2 to 15 seconds
  while the editor is not there. A cable: `adb reverse tcp:9334 tcp:9334`; a LAN: the editor's address in the option and `*` or the card's address in
  the setting. Not encrypted (`ws://`): cable or a network you trust, and never ship a build exported with the option on. It is built only into a
  `template_release` compiled with `html_ui_release_devtools=yes` (**off by default**; also needs modules/websocket). Without it the export option does
  nothing (no error), and the template is smaller (the web one by about 480 KB of WebAssembly, 165 KB zipped). Web exports use the browser's own WebSocket (`ws://127.0.0.1` is allowed from an https page; another address is
  not). Details: `DESIGN.md`, "DevTools on a release export".
- From script: `el.add_event_listener("click", callable)` (a name one slip from a real event, `"clck"` or `"onclick"`, is warned about and still added).
  A link that goes elsewhere is the game's to follow: `<a href="https://...">` (any `href` that is not a `#fragment`) emits
  `view.link_clicked(href, element)` and the engine opens nothing. Bubbling, capture, `prevent_default()`, and `stop_propagation()` are the DOM's.
  A handler may rebuild the page it is called from (remove its own row, add new elements): the event goes on along the path it had when
  it started, an element removed on the way hears nothing more and an element made in the handler never hears this event. `focus()` on
  another element inside a `blur` or `focusout` handler wins over the focus change that was under way (as in Chrome).
- A disabled button, input, select, or textarea (or one in a disabled `fieldset`) gets no `mousedown`, `mouseup` or `click`, and nothing above
  it does either: no check in the handler is needed. Pointer and hover events still come.

Events: the DOM's pointer, mouse, key, focus, `input`, `change`, `submit`, `scroll`, `toggle`, `transitionend`, `animationend`, drag and
`cancel`/`close` events, plus `on:action.<input_action>`, `holdstart` `holdprogress` `holdcomplete` `holdcancel`, and the gestures `-godot-swipe`,
`-godot-pinch`, `-godot-rotate`, `-godot-long-press`, `-godot-doubletap`. `contextmenu` covers right click, long press, the Menu key, and pad Y.
A tap is a `click` (with `mousedown`, `mouseup` and focus) as in a browser, whether or not the project emulates the mouse from touch
(`input_devices/pointing/emulate_mouse_from_touch`); a finger that travels, scrolls, drags, or pinches makes no click.
A panel that scrolls only up and down needs `overflow-x: hidden` beside `overflow-y: auto`: `overflow-y: auto` alone makes the other axis `auto` too, as in
CSS, and a slanted swipe then pans content that is a little too wide. A hidden axis is moved only by a script, never by a finger, its fling, a trackpad,
or the stick; `touch-action: pan-y` holds a finger and its fling to one axis.

Selecting text by touch is off. A phone browser selects the word under a long press and a page of text for a reader or a log wants that; set
`touch_text_selection = true` on the view (default: the project setting `html_ui/gestures/touch_text_selection`). A long press on text then selects
the word, with two drag handles (44 px targets) and a bar offering Copy and Select All; the finger that made the selection keeps extending it, the
view scrolls when a handle is held near an edge, and a tap elsewhere ends it. The page gets `-godot-long-press` first (cancel it and nothing is
selected), then no `contextmenu`, no click, `pointercancel`; a finger on a handle or the bar is never the page's. Text in fields, buttons, links,
draggable elements, and `user-select: none` is not selected (so a HUD or a menu keeps its long press: put `user-select: none` on game chrome,
leave it off body text). Style the highlight with `::selection { background-color: ... }`. `get_selected_text()`, `clear_selection()`, and
`select_all_text()` are the script side. Cost: nothing while no text is selected; a selection walks the page's text when the page changes and measures the selected lines on each frame.

Text fields have a context menu (`<input>` of the text kinds, `<textarea>`): a right click, a long press, the Menu key, Shift+F10 and pad Y open Undo,
Redo, Cut, Copy, Paste and Select All (Undo and Redo only in a field that can be edited), after the `contextmenu` event: `preventDefault()` on it, or
`data-godot-context-menu="off"` on the field, and there is no menu. Items that cannot be chosen are greyed (no selection: Cut and Copy; a password:
Cut and Copy; nothing on the clipboard: Paste; a readonly field: Cut, Paste, Undo, and Redo go). Arrows, Home, End, Enter, Space (pad: up, down, A) move and
choose, Esc (pad B), a press outside or a focus change closes it, and the field keeps its focus and selection. On a touch screen a long press on a field,
empty or not, shows the same menu as a bar above the finger with only what can be done, so a phone can paste into an empty field. On the web the clipboard
is read asynchronously: Paste is always on, and the paste lands a moment later (when the clipboard text changes, else after 0.7 s; the browser may ask for
permission to read it the first time). Theme it as a part of the field: `input::-godot-context-menu` (the box: `position: fixed`, in the top layer),
`::-godot-context-item` (a row; `[aria-disabled=true]` cannot be chosen, `:focus-visible` is the one the keyboard, the pointer or the pad is on,
`[data-godot-pointer=touch]` in the touch bar) and `::-godot-context-separator`. A row's `data-godot-action` is `undo`, `redo`, `cut`, `copy`, `paste`, or
`select-all`; the menu is an internal part of the field, not one of the children a script sees. The rows are made when the
menu opens: no cost while it is closed.

Selecting text with the mouse is off too, and for the same reason: in a game a press and a drag on a label, a panel, or a HUD means a button or a handle,
and a highlight there is a bug. For a lore page, a log, or a chat set `mouse_text_selection = true` on the view (default: the project setting
`html_ui/gestures/mouse_text_selection`). Then a drag from text selects by character, a double click a word (a drag after it goes by word), a triple
click the block (the text of a paragraph or list item), Shift+click extends, a click elsewhere ends it, and Ctrl+C (Cmd+C) copies it. It is the same
selection as the touch one (same highlight, `::selection`, `get_selected_text()`), with no handles and no bar. The page keeps its mouse events;
`preventDefault()` on `mousedown` or `pointerdown` keeps a press from selecting, and links, fields, buttons, and `[draggable]` are not selected by a press
on them. `user-select: none` is skipped (a child with `user-select: text` is selectable again) and `user-select: all` selects the whole element at one
click (a code to copy: `.code { user-select: all }`). The view scrolls when the pointer is held near the edge of the container the text is in. The text
cursor is not set for you: give body text `cursor: text`.

Logs and chats. Three things a log needs, each cheap. (1) `-godot-scroll-follow: end` on the scroll container keeps it at its end as lines are added; the user
scrolls up to read and it stays put, and when they scroll back to the end it follows again (the `scroll` event is raised when it moves it). (2) Scroll
anchoring is on as in Chrome (`overflow-anchor: auto`): when something above what a container shows grows, shrinks, or arrives (a line inserted above, an
image that loads), the scroll offset moves with it, so what is being read does not jump; `overflow-anchor: none` turns it off for a container or a box.
A container at its start is not anchored, and following the end takes the place of anchoring while it is pinned. A `bind:virtual` list is never anchored: it keeps its own offset exact as rows are recycled. It works on the vertical axis only.
(3) `element.insert_adjacent_html("beforeend", "<div class='line'>...</div>")` adds a fragment at `"beforebegin"`, `"afterbegin"`, `"beforeend"` or
`"afterend"` of an element: only the fragment is parsed, and only its nodes are styled and laid out, so one line costs the same in a log of 5,000 lines as
in one of 250 (`[HtmlUI][Scale][Guard][ScrollKeep]` counts it). `inner_html` on the log replaces and rebuilds all of it: do not use it to append. Escape what
a player typed first, or build the line with `create_element()` and `text_content`.

### Bindings

| Attribute | Effect |
| --- | --- |
| `{{ expr }}` in text or an attribute value | the value, as text (never markup) |
| `bind:text`, `bind:html` | element content; `html` is sanitised (scripts, handlers, and styles removed) |
| `bind:attr.<name>` | attribute; false removes it (`bind:attr.disabled="gold < price"`) |
| `bind:class.<name>`, `bind:class` | toggle one class; add a class list from a string |
| `bind:style.<prop>[.<unit>]` | inline style: `bind:style.width.%="hp * 100.0 / max_hp"` |
| `bind:move="200ms ease-out"`, `bind:leave="200ms"` beside `bind:for` | rows slide to their new place; a removed row stays that long with the class `leaving` (style its exit with it), out of the layout and dead to input. Entering is `@starting-style` |
| `bind:virtual="48px"` (and `bind:overscan="4"`) beside `bind:for` | a list of thousands: only the rows in view and the overscan are built, between two spacers, and a row that scrolls out is rebound to the item that scrolls in. See "Virtual lists" below |
| `bind:roll="600ms ease-out"` beside `bind:text` or `{{ }}` | when one number in the text changes, it counts to the new value in its own format (`$1,300`); the first value shows at once |
| `bind:show` | `display` only; the element and its bindings stay live |
| `bind:if` | in or out of the page; state inside is kept, bindings are suspended. `get_element_by_id()` is null while out |
| `bind:for="item in list"` or `"item, i in list"`, with `bind:key` | one copy per row, on the element or on a `<template>` around several. **Always give a key** |
| `bind:value`, `bind:checked` | two-way with a form control, rows included (`bind:value="item.name"`) |

- Expressions are Godot `Expression`s and may only read. Integer division is integer division: write `100.0 * a / b`.
- Choose between two values with `a if x else b` or `x ? a : b`: `bind:text="'On' if music else 'Off'"`. Only the chosen side is evaluated, so `item.name if item else ''` is safe when `item` is null (a path that does not resolve on the side not taken is no error). `and` and `or` evaluate both sides. An evaluation reads every path its text names once, the side not taken too, however often the text repeats the path: `hp + hp * 2` runs the getter of `hp` once, so a getter on the model is a script call per evaluation, not per mention.
- The model can be an Object, Resource, Dictionary, or Array. A `Resource` that calls `emit_changed()` needs no `notify_changed()`.
- `notify_changed("items[3].count")` runs the bindings that read that path, anything under it or over it. `notify_changed("")` runs all.
- A change to one field of one row costs that row (`notify_changed("items[3].count")`: the bindings of row 3 and what reads that path are looked at, not the other rows). `notify_changed("items")` means "anything under items may have changed", so it asks every binding in every row (2,000 rows of 6 bindings: 12,000). When entries only came, went or moved and none changed in place, call `notify_list_changed("items")` (`HtmlView` or `HtmlElement`): the list is matched with its rows again and what reads the list as a whole (`items.size()`, `items[0].name`) is re-evaluated, the bindings inside the rows are not (a row more in 2,000: 8 evaluations, not 12,000). Rows are cloned by the DOM in one walk, and bindings with the same expression text share one parsed `Expression`.
- **Virtual lists** (`bind:virtual`, task 631). `<div class="list"><template bind:for="item in items" bind:key="item.id" bind:virtual="48px">...</template></div>` with `.list { height: 480px; overflow: auto }` and `.row { height: 48px }` builds about 15 rows for 100,000 items (the rows in view, one for a part row, and `bind:overscan` more on each side, default 4), however long the list. Rules:
  - **The container is the template's parent and must scroll** (a definite height and `overflow: auto` or `scroll`; the console warns once when it does not). Its other content may come before and after the list; only one `bind:virtual` list to a container. Block layout or a column flexbox: not grid, nor a row or wrapping flexbox (the rows stack in one column).
  - **Every row is exactly the height given** (`height: 48px` on the row, margins included in it): the scroll size is `count * height`, and a row of another height puts the rows after it off by the difference. The height is a fixed px number; variable heights are not supported yet. A list over 16,000,000 px (333,000 rows of 48 px) loses whole-pixel precision and the console says so.
  - Two spacers (`<div data-virtual-spacer aria-hidden="true">`) stand for the rows before and after the window, so `:first-child`, `:last-child`, `:nth-child()` and `+` see them and only the built rows: stripe with `bind:class.odd="index % 2 == 1"`, never with `:nth-child`. Find in page, `query_selector_all`, and a screen reader's tree see the built rows only (the tree reports the real count and position, below).
  - **A row is rebound, not made again.** A row that leaves the window takes the next item that enters: its `item` and `index` change, and the bindings that read them are evaluated, nothing else. So `transition` on a row's colour animates between two items' looks (set `transition: none` on rows), typed text in a row's input and a nested scroll position stay with the row, and an element you kept from `get_virtual_row()` shows another item after a scroll. Keep state in the model, not in the row.
  - **Keys** work as in a plain list but only the window's keys are worked out (18 at a time, not 100,000): a key is how a row stays with its item when items come and go (`insert`, `remove_at`, a swap). Without `bind:key` the rows are matched by index. Items are read by index from an Array or packed array and an integer count (`bind:for="i in 100000"`); a Dictionary or other iterable is read through whole on each change (no DOM, but a cost that follows the list). Do not give `bind:for` an expression that builds a new list on every change (`items.filter(...)`): it runs on every row you scroll past.
  - **Scroll to an item** with `list.scroll_to_index(5000, "start" | "center" | "end" | "nearest")` on the container: it knows the row height, builds the rows, and returns `false` outside the list. `list.get_virtual_range()` is the items built (first, one past the last) and `list.get_virtual_row(i)` the row element or `null`. Focus a row you scrolled to with `list.get_virtual_row(5000).get_children()[0].focus()` after `scroll_to_index`.
  - **Focus and the pad.** Tab, Shift+Tab, and the D-pad step to the next built row, which scrolls into view, so the window follows and rows are always built ahead (the overscan is why). The row that holds the focus is never rebound under it: if a scroll takes it out of the window it is removed and the focus goes (as for any removed element). Tab into a long list from outside lands on the first or last built row, not on item 0 or the last item: give the list a roving `tabindex` (one row 0, the rest -1) or a button that calls `scroll_to_index`, if the page needs to enter at a place.
  - **Accessibility.** Rows report their real 1-based position and the list the real count (`items=100000 item=60001` in `get_accessibility_tree_text()`), for a `ul`/`ol`, `role="list"` with `listitem` rows, and `role="listbox"` with `option` rows. The spacers are `aria-hidden`.
  - A change to the list costs the window, not the list: `notify_list_changed("items")` after an insert, remove, or move re-matches the 18 rows (an item inserted at the front of 100,000: 0 rows made, 1 recycled, about 6 evaluations), and `notify_changed("items[99000].name")` for a row that is not built costs nothing.
  - Counters: `get_binding_stats()["rows_recycled"]`.
- Do not call `notify_changed()` from something a binding reads (a method in `bind:if="shown()"` that notifies a path the same binding reads): that is a cycle. A flush stops after 64 passes over the bindings, drops the rest of the update, and reports once in the HtmlView console (and the log) a warning "the data bindings did not settle" naming the binding and its element. A write that changes another value once and notifies it still updates what reads it; only a loop is cut. Notify from where the data changes, not from where it is read.
- A component that edits, in place, a list or Dictionary the page handed it (`bind:attr.nodes="items"`, the kit's `<ui-tree>` expanding a node) announces it with `host.notify_bound_changed("nodes")` (`HtmlElement`; the attribute's name, empty for every attribute binding on the element): what the page's binding on that attribute reads is marked changed, so the page's other bindings of `items` update. `notify_changed()` on the host is about the component's own model, not the page's; a component that writes into data it was given and does not call this makes the debug build warn about the page's binding.
- Nothing updates if you forget to notify, unless the model announces itself (next bullet). `bind_poll = true` hides that bug at a cost per binding per frame; do not use it as a fix. A debug build finds the bug for you: every frame it evaluates a few bindings again, and one whose value changed with nothing announced warns once with the page line and the path (`its value changed without a notify_changed("items[3].count")`; the project setting `html_ui/debug/warn_unnotified_changes` turns it off, release builds never check, and the checks are not counted in `get_binding_stats()`). A value that changes on its own (the time) needs `bind_poll`.
- **A model that notifies itself** (task 654): extend `HtmlModel` and mark variables `@observable` (or put `@observable` before `extends` for all of them): the compiler gives each a setter that calls `notify_changed(&"name")`, so `gold += 10` updates what reads `gold` with no `notify_changed()`. It is the narrow notify: 500 bindings of which 2 read `gold` cost 2 evaluations. Works the same in `.gdb`.

  ```gdscript
  @observable
  extends HtmlModel

  var gold := 0
  var items: Array = []        # replaced by assignment: announced
  var _cache := {}             # underscore names are left alone

  func pick_up(item) -> void:
  	items.append(item)
  	notify_changed(&"items")    # in place: announce by hand (an Array and a Dictionary cannot tell)
  ```

  - Rows that are models update one row: `items[3].count += 1` with `HtmlModel` items evaluates row 3's bindings only. Rows that are Dictionaries cannot announce: `notify_changed("items[3].count")` as before.
  - A derived property (a getter) and a method call on the model are evaluated on every announcement from that model, because they may read anything: keep them few on a model with many writes, or make the derived value a variable the script sets (it is then narrow).
  - `HtmlView` itself as the model (the example in section 3) cannot extend `HtmlModel`: use `notify_changed()` there, or a separate model object.
  - Any Object with a `property_changed(name)` signal works too, `name` being the property: a member that has a setter is then looked at alone; a plain variable the script announces by name, and any other first argument, evaluate every binding that reads the object (as `changed` does).
- Setting `el.value` or `el.checked` from script fires no event and does **not** write back to the model. Change the model instead.

### Godot elements and CSS

- `<godot-input action="x">`: glyph of the key or button on the device in use. An action bound to a physical key shows that key's name on the player's layout; a display server with no layout (the web, headless) shows the physical key's own name, and the prompt asks nothing there, so the console stays quiet. Punctuation keys show their character (`[`, `,`, `\`), with art where the pack has it; their glyph token stays the engine's name (`BracketLeft`). In code, `HtmlInputGlyphs.get_active().describe_action("jump", HtmlUI.get_input_device(), HtmlUI.get_gamepad_family())` returns what it would draw. A prompt is redone only when what its glyphs came from changed (device, family, layout, bindings), not on every page change. `<lottie src>`; `<img>`, `<svg>`, `<video>`, `<audio>`, `<canvas>`, and `<iframe src>` work.
- `<canvas>` showing a `SubViewport`: `canvas.set_canvas_viewport($SubViewport, true)` keeps the viewport's size at the canvas's content box in device pixels (box x view scale x window stretch), so a 3D picture is rendered at the size it is shown; add `Vector2i(1920, 1080)` as a third argument to cap it (the box's shape is kept, 0 frees a side). Without `true` the size is yours. Size the canvas with CSS. Do not also set `SubViewport.size` from script; CSS transforms are not counted; a hidden page or boxless canvas keeps the last size; of several canvases resizing one viewport, the last given it wins; a viewport under a stretching `SubViewportContainer` is left alone. Pointer events are not forwarded into the viewport: map them with the box and `viewport.size` as they are now.
- `<godot-slot name="x">`: the child Control named `x` follows this box. It draws over the page whatever the `z-index` and is not clipped by
  `border-radius`. A child Control that no slot names is hidden, with a warning.
- `element.on_draw(callback)` (a graph, a radial meter, a minimap): drawing with `CanvasItem`'s calls that sits in the page. Unlike a slot's Control it is in the
  page's own z-order (over the element's background, under its border, text and children, under a later `z-index`), inside the rounded `overflow: hidden`
  clip and the opacity, transform, and filter around it. See Recipes.
- Device and state: `:-godot-device(gamepad)` as an ancestor (`:-godot-device(touch) .hint`), `:-godot-gamepad` on the focused element,
  `:-godot-inert`, `:-godot-drop-target`, `:-godot-dragging`, `@media (input: gamepad)`.
- Focus ring: a keyboard- or pad-focused element gets the user agent's `:focus-visible { outline: auto 1px ... }`, Chrome's ring. As in Chrome, `outline-style: auto` draws a 2px ring whatever `outline-width` says, with a 1px white line round its outside (near black under `color-scheme: dark`; `outline-color` colours only the ring) and rounded corners (your `border-radius` grown by the offset, else 2 or 3px), and `outline-offset` is 0 (1px on a link, 2px on a check box or radio button), so your own `:focus-visible { outline: 3px solid ... }` sits just outside the border box unless you set the offset. A solid outline follows your `border-radius`, and is square round a native control you have not given one (a radio button and a switch stay round). As in Chrome, a button clicked with the mouse has no ring until the next key that is not held with Ctrl, Alt, or Meta (or a pad direction with nowhere to go), which shows it where it is, even on a page with nothing else to move to; `focus()` from a script shows it only once the keyboard or a pad is in use. `outline: none` (or `0`) removes it, as in a An outline, the ring included, is cut off by an ancestor with `overflow` other than `visible`, as in a browser: give a control at the edge of such a box room, or draw the ring inside it (`outline-offset: -2px`).
- Which keys ring a clicked element: by default (Chrome's rule) any key not held with Ctrl, Alt, or Meta shows the ring of what already has the focus, so a player who clicks a menu button and presses W or Space sees it. In a game set `view.focus_visible_keys = HtmlView.FOCUS_VISIBLE_KEYS_NAVIGATION`: only Tab, Shift+Tab, the arrows, Enter, keypad Enter, Escape, Home, End, and the pad's directions and confirm (A, Cross) do. Space still presses the focused button, but shows no ring and does not count as using the keyboard (nor do letters, digits, or a `data-shortcut` key). A key that moves the focus still rings where it lands (arrows, Alt with `accesskey`, type-ahead in a menu), and so does a script's `focus()` once the keyboard is in use.
  browser, and nothing else draws one, so give the element another focus look (a border, a background) when you do. Hiding the ring does not stop focus moving; it
  stops a keyboard or pad player seeing where it is, so keep some focus look. The UI kit's rings are a `box-shadow` that a game restyles or hides from its own sheet
  (tokens `--ui-focus-ring`, `--ui-focus-ring-inset`, `--ui-focus-ring-danger`, `--dlg-focus-ring`, plain rules of the same weight, an outline over the top): `kits/game_ui/ui_kit/README.md`, "Focus rings".
- Focus: arrows and D-pad move spatially with no set-up. The one exception is a focused widget of section 7 (a tab, a menu item, a grabbed splitter), which takes the arrows along its own axis; the shoulder buttons scroll a page, except where a tab list is in reach (they change tab). `-godot-focus-group: group up down` keeps the arrows inside except in the listed
  directions and remembers the last child; `-godot-focus-wrap: wrap` wraps. Anything else focusable needs `tabindex="0"`.
- Scrolling panels (`overflow: auto`) are walked by the arrows and the D-pad: no script needed. From inside one, its own rows come first, scrolled into
  view; where the next is more than a panel's height (or width) past the edge, or nothing focusable is left that way (text after the last row), a
  press scrolls 40 px, and the focus leaves only once the panel is at its end. From outside, the rows that show come before the ones scrolled away.
- Large print: `view.text_scale` (and the project's `html_ui/accessibility/text_scale`) multiplies font sizes and fixed line heights (`24px`, `12pt`,
  `vh`), as a browser's text-only zoom does: no second style sheet for them. Widths, heights, padding, and letter spacing in px stay; write the ones
  that must grow with the text in `em`, `rem`, `ch`, or `lh`.
- Where a direction goes: `nav-up`, `nav-down`, `nav-left`, `nav-right` (`auto` or `#id`, CSS UI 4's draft properties) on an element decide where that
  direction goes from it, for the arrows, the D-pad, and `move_focus()`: `#play { nav-down: #quit }`. A target that is missing, hidden, disabled or
  inert gives no answer, and the direction goes by position as it would have.
- Shortcuts: `accesskey="k"` acts on Alt+K (Ctrl+Alt+K on macOS), as Chrome does: the element takes focus and is clicked; a text field, select, or
  range is only focused; elements sharing a key take turns. `data-shortcut="action"` (the counterpart of `BaseButton.shortcut`) clicks the element
  when that InputMap action is pressed, key or pad, while the view has focus or is the top screen of an `HtmlScreenStack`. The rules: the first
  enabled, drawn, non-inert element that names the action is pressed (a dialog that is open limits it to the dialog); a focused text field keeps
  the keys it types with (a letter, Backspace, Enter, the arrows), but F-keys, Escape, and Ctrl combinations still reach the shortcut; the view's
  own actions (`ui_accept`, the four directions, `ui_focus_next`/`ui_focus_prev`, the page keys, `ui_text_*`) are never shortcuts; an open popover
  or dialog takes `ui_cancel` first; a `action` listener that calls `prevent_default()` stops it. The accessibility tree shows the keys. An
  element with `-godot-hold-duration` starts its hold instead of a click.
- Focus entry: when focus comes to the view from a Control (Tab into it, or `grab_focus()`), the element that had it last takes it, else the
  `autofocus` element, else the first of the tab order. A click picks its own element. Tab past the last (Shift+Tab before the first) goes on to
  the next Control.
- A held D-pad direction or stick steps once, then repeats after 400 ms every 140 ms (project settings `html_ui/input/gamepad_repeat_delay` and
  `gamepad_repeat_interval`) until it is let go; a stick's stream of motion events is one push. A focused `<input type="range">` takes left and right
  from the pad (up and down on a vertical one) and changes its value, and a closed `<select>` takes left and right and changes its option, both
  repeating while held; the other directions still move the focus off them. A list box (`multiple` or `size` above 1) keeps the focus moving.
- Local co-op, split screen (more than one person in one page): `view.set_player_device(1, device)` gives the joypad `device` (the `device` of its `InputEventJoypadButton` events) to player 1; players 1 to 7 each have a focused element of their own, moved by their pad only, with their own `:focus` and `:focus-visible`, `focus` and `blur` events, accept, `data-shortcut`, `hold-action`, and held-direction repeat. Player 0 is the keyboard, the mouse, touch and every pad nobody holds, and a view with no other player is exactly what it was. A player's pad works whether or not the view has Godot's focus and is heard by nothing else. It starts with nothing focused: its first push focuses the first element it may have (or `view.set_player_focus(1, el)`). `event.player` says whose an event is; `view.move_focus(dir, player)`, `focus_next_element(backward, player)` and `route_action(action, pressed, strength, echo, player)` act for one player. Style it: an element a player has focused has `data-focus-player="1"` (`"0 1"` when two are on it), so `[data-focus-player~="1"]:focus-visible { outline-color: orange }`; the user agent rings players 1 to 7 in a colour each, and player 0 keeps the one ring. `<div data-player="1 2">` lets only those players move their focus into it (the nearest such panel decides; elements outside any are everyone's). `<godot-input action="accept" player="1">` shows that player's pad. The first player's alone: the open select picker and context menu, the virtual cursor, stick scrolling, drag and drop, IME, and the virtual keyboard; a modal dialog takes every player's focus. `clear_players()` goes back to one.
- Hold to confirm: `-godot-hold-duration: 0.8s`, `on:holdcomplete`, and `var(--hold-progress)` from 0 to 1.
- `text-decoration` also draws on the text of the elements inside, but not on floats, absolutely positioned boxes or inline-blocks. `text-decoration: none` on a child does not remove it.
- Check boxes and radio buttons are drawn as Chrome draws them: the mark is a share of the box and grows with `width` and `height`, and a box that is not square gets a square of its shorter side, centred. A `<button>` whose height comes from `min-height` centres its text in it. `outline: none` and `outline: 0` draw no focus ring (an unstyled control keeps the default one).
- Text: `all: unset`, `-godot-typewriter: 40cps`, `-godot-text-effect: wave`, `-godot-text-rendering: msdf` for text scaled by a transform, `-godot-outline: 1px #000` for a ring round the glyphs and the raster pictures (section 6, rule 9).
  A running typewriter or text effect, a find, a touch selection, and `mix-blend-mode` repaint only the boxes whose picture changed, so they cost what they cost on a small page. Text an effect moves is never culled on a long page (it can move further than the margin).
  A `-godot-text-effect` declaration is read into one program that every element with the same text shares (not if it uses `em`, `rem`, viewport units, or a colour that is not `#hex`, which read the element's own style), so fifty labels with `wave` cost one parse, and an expression's constants are folded and its repeated parts worked out once. An `offset-path` is read and flattened once and kept (the 24 last used): animating `offset-distance` along a `path()`, `polygon()`, `inset()`, or an ellipse is a bisection a frame, a `circle()` is a formula, and no outline is made again until the path, its box, or the element's place changes.
- `on_draw`: `queue_redraw()` repaints that element's chunk only (nothing else of the page), and costs the callback plus recording its draw calls (every call is a canvas command, so draw only what shows). It makes the chunk a stylebox chunk, which the incremental paths that skip a moving element (a transform-only patch) do not take.
- Live things on a big page: a `<canvas>` drawn in place every frame (`update_canvas()` after the same-size pixels change) builds no display list, `HtmlElement.set_shader_parameter()` repaints that element's chunk only, and a pointer moving over a shader that reads `html_pointer` or `html_hover` repaints the chunks of those shaders only. A canvas whose image changed size, a shader used as a mask or border image (`has_shader_pictures`) and the rarer events (fonts or images arriving, a new scale, the view becoming visible) still rebuild the page once.
- Big text: from `html_ui/text/msdf_min_size` (64 px) up, and for scaled text, glyphs come from MSDF atlases (`-godot-text-rendering: auto`); smaller text from hinted bitmaps. MSDF edges are only as good as the font module's field: a pixel level with the tangent of a very sharp serif tip used to read "inside" by rounding noise and drew specks around the letters (task 581, fixed in both text servers; a Label with an MSDF font had them too), and past such a tip the extension of its edge drew a faint hairline across empty ground (through the bowl of an 'a', grey dots by its foot; task 589, fixed there too: a pixel whose true distance puts it well outside gets that distance). If a font still shows stray marks at big sizes, `-godot-text-rendering: bitmap` on that text is the fallback; there is no automatic one.
- First big or transformed text, natively as well as on the web: making MSDF glyphs costs tens of milliseconds in the first frame of a page with big text (about 60 ms for the UI kit's main menu), and natively, for a page of tilted or scaled text with several faces, most of a first open of 60 to 130 ms on a 24-thread PC (the Library Game's pages, tasks 1221 and 1222; the second open takes 2 to 5 ms). The glyphs of all the text a page is about to draw are made together on the worker threads, so more cores help; a web export without threads makes them one after another. A synthetic slant or bold is a set of glyphs of its own, and is kept like the others. Set `html_ui/text/glyph_cache_folder` to `user://glyph_cache` and a returning visitor gets them from a file, byte for byte the same glyphs (off by default). The first visit makes them as before and writes the file about 1.5 s after the first draw, a little in each frame so that no frame is held up, however many atlas pages the font has (CJK text makes a dozen; the file of 400 such glyphs is about 4 MB and takes a couple of seconds of frames). On the web a cache over 512 KB is stored as several `.msdfcache` files, so that the browser copies no more than about half a megabyte into IndexedDB in one task; a set cut off part way (a closed tab) is never read. To cover first visits too, run the game once from the editor with a `res://` folder and export it with `*.msdfcache` in the preset's non-resource filters.
- Texture filter: the page samples everything it draws (glyphs, images, gradients) with the view's effective `texture_filter`: its own, else the one it inherits from the controls above it, else the project's (`rendering/textures/canvas_textures/default_texture_filter`). Only `image-rendering: pixelated` images stay Nearest whatever it is. Scale pixel art by a whole number where you can: a scale that puts a screen pixel's centre exactly between two source pixels (8 px drawn at 100 px) may round either way on different GPUs. A Label does the same, so in a project that defaults to Nearest, text drawn from MSDF glyphs (64 px and up) is a staircase, and a view of smooth text sets `texture_filter = TEXTURE_FILTER_LINEAR` (the pixel art scenes' roots can set Nearest).
- Light mask, material, visibility layer: the view's own `light_mask`, `material`, and `visibility_layer` reach the page as they reach a Control's drawing (a `Light2D` with a matching `range_item_cull_mask` lights it; a viewport `canvas_cull_mask` without the layer hides it). A `material` on the view (or its parent's, with `use_parent_material`) works as on a `CanvasGroup`: the page is drawn into a picture of its own and the shader draws that picture, which it reads with `uniform sampler2D page : hint_screen_texture; ... texture(page, SCREEN_UV)` (`COLOR` starts white, `TEXTURE` is not the page). It costs an offscreen picture the size of the view plus one pass, and that picture is not lit by 2D lights (the item that shows it is, with the view's light mask). No material, no cost. Pieces the painter draws into a viewport of their own (`mix-blend-mode`, `isolation`, some filters) are not lit by the scene's lights.
- Engine art: `-godot-stylebox: url(res://x.tres)`, `-godot-material: url(res://x.tres)`, `background-image: shader(url(res://x.gdshader))`.
- Effects: `-godot-effect: glow(4px #fc0)` is one of five built-in shaders on the element and what is inside it (an icon, a label, a whole card), with no shader file to write:
  `glow(<radius> <colour>)` (a halo of the radius round whatever is drawn, in the colour), `dissolve(<0..1> <edge colour>)` (burns away along a noise field; 0 whole, 1 gone), `shine(<0..1> <colour>)` (a diagonal band of light sweeps across the border box; 0 just before it, 1 just past it),
  `colorize(<0..1>)` (0 is greyscale, 1 the picture's own colours) and `crt(<0..1>)` (scan lines, a colour fringe, and a dark edge; 0 leaves it as it is). A number may be a percentage. Leave a value out for its default (`glow()` is 4px gold, `dissolve()` 0, `shine()` 0, `colorize()`, and `crt()` 1).
  It is a shorthand for `-godot-material: url(html-effect:glow)`, `-godot-shader-params: radius 4, glow_color #fc0`, and `-godot-material-margin` (the room the glow needs round the box, none for the others), so it takes the element's one material layer (it wins over a `filter` on the same element, and the effect's own `-godot-material` is replaced by a later one), a sandboxed page may use it (it is the engine's code), and `getComputedStyle` reads the three longhands. One effect at a time. To fade one in or out, give the resting state the same effect at no strength (`glow(0px transparent)`, `dissolve(0)`, `colorize(1)`, `shine(0)`, `crt(0)`) and change the value: `transition: -godot-effect 0.3s` blends the numbers and the colour, and the same goes for an animation or a `@keyframes` step. Going from `none` to an effect (or the reverse) switches halfway, as `-godot-material` does. A script can drive the uniforms (`set_shader_parameter("progress", 0.4)`; the names are `radius` and `glow_color`, `progress` and `edge_color`, `position` and `shine_color`, `amount`, `strength`).
  On the web each effect's shader is about 55 KB of download, so an export bakes only the effects that a project file mentioning `-godot-effect` also names. CSS fetched at run time (a server, a mod) is not seen: set `html_ui/export/bake_shaders` to Always, or the first use of an effect compiles it in the frame.
- An image can be any texture resource: `<img src="res://icon.tres">`, `url(res://icon.tres)`. An AtlasTexture draws its region; for a packed sheet turn on its `filter_clip`, or neighbouring sprites can show at its edges.
- Run-time pictures (a save thumbnail or avatar in `user://`, mod art): a picture file that changes on disk is read again by itself (its modified time or length is looked at about once a second; one that was missing is tried again when the file turns up), and every view that uses it lays out and paints again. A file rewritten at the same length inside one second is not seen: call `view.reload_image("user://thumb.png")`. Pictures nothing draws any more are dropped, least recently used first, once the cache is over `html_ui/images/cache_megabytes` (64; a picture a view draws is never dropped), so a page that is shown again after a long session may load its pictures again.
- Sound and rumble: `-godot-sound-hover` (and `-press`, `-focus`, `-open`, `-close`, `-change`) names a cue of an `HtmlSoundTheme`; `-godot-haptic: light`.
- Theme: `var(--theme-Button-font_color)` reads the Godot theme; `Theme.stylesheet` goes the other way.
- Translation is on by default: static page text is a message. `translate="no"` opts out, `data-tr="KEY"` names the key, `bind:text` is not translated.

## 5. CSS: what works and what does not

Assume a property works if current Chrome has it. These are the ones worth knowing about, because an agent tends to avoid them or to
reach for them.

Works, so use it:

<!-- check:supported -->
`display: grid`, `grid-template-rows: subgrid`, `grid-template-rows: masonry`, `columns: 2`, `position: sticky`, `aspect-ratio: 1`, `inset: 0`, `width: 100dvh`,
`anchor-name: --a`, `position-area: top`, `position-try-fallbacks: flip-block`, `backdrop-filter: blur(4px)`, `filter: blur(2px)`, `mix-blend-mode: multiply`,
`clip-path: circle(40px)`, `mask-image: linear-gradient(red, blue)`, `perspective: 100px`, `animation-timeline: scroll()`, `view-transition-name: a`,
`transition-behavior: allow-discrete`, `color: oklch(0.7 0.1 200)`, `color: light-dark(red, blue)`, `color: color-mix(in oklab, red, blue)`,
`text-wrap: balance`, `line-clamp: 2`, `scroll-snap-type: x mandatory`, `content-visibility: auto`, `contain-intrinsic-size: auto 40px`,
`image-rendering: pixelated`, `user-select: none`, `writing-mode: vertical-rl`, `scrollbar-width: thin`, `padding: env(safe-area-inset-top)`,
`translate: 4px`, `scale: 1.1`, `rotate: 4deg`, `-godot-focus-group: group up down`, `-godot-focus-wrap: wrap`, `-godot-hold-duration: 0.8s`, `nav-down: #quit`,
`overflow-anchor: none`, `-godot-scroll-follow: end`, `-godot-layer: viewport`, `margin-left: calc(sibling-index() * 8px)`, `transition-delay: calc(sibling-index() * 50ms)`, `order: calc(sibling-count() - sibling-index())`,
`-godot-typewriter: 40cps`, `-godot-text-effect: wave`, `-godot-text-rendering: msdf`, `-godot-haptic: light`, `-godot-outline: 1px #000`, `-godot-effect: glow(4px #fc0)`

Also: `:has()`, `:is()`, `:where()`, nesting, `@layer`, `@scope`, `@container`, `@property`, `@starting-style`, `@supports`, `@font-face`, `calc()`, and `clamp()`.

`sibling-index()` and `sibling-count()` give an element its place among the elements of its parent (from 1; text and comments do not count) and
how many there are, so one rule staggers a list: `.card { transition-delay: calc(sibling-index() * 50ms) }`. They stand where a number or a
`calc()` of one does (`order`, `z-index`, `animation-delay`, `width: calc(sibling-index() * 8px)`, `width: calc(100% / sibling-count())`);
`width: sibling-index()` is no length and the declaration is dropped, as in Chrome. In a custom property they stay as written and the element
that reads it through `var()` counts, so `--i: sibling-index()` on a list is read by each item as its own place. A pseudo-element counts as its
element. Putting an item in or taking one out restyles the items after it (all of them for `sibling-count()`).

A panel that opens to its content height needs no fixed height to animate to. Put `interpolate-size: allow-keywords` on the page (it is inherited),
and `height`, `width`, `min-*`, `max-*`, and `flex-basis` transition and animate between a length and `auto`, `min-content`, `max-content`, or
`fit-content`: `.panel { height: 0; overflow: hidden; transition: height 0.2s } .panel.open { height: auto }`. Without it `auto` still flips at the
half, as in Chrome. `calc-size(<basis>, <sum>)` works a size out of the size a keyword gives (`size` in the sum): `height: calc-size(auto, size + 40px)`,
`width: calc-size(max-content, size * 0.5)`; the basis is `auto`, `min-content`, `max-content`, `fit-content`, a length, `any` or another `calc-size()`, and
percentages in the sum are of the containing block. It is valid where the sizing keywords are (`width`, `height`, their `min-` and `max-`, `flex-basis`) and
nowhere inside another `calc()`. `max-height: none` does not mix with a length (use `max-height: max-content`). Layout limits: the sum applies to blocks,
flex containers and items and grid containers; a grid item (and an intrinsic width taken by a parent) sees the keyword alone, and a `min-height` or `max-height` with a keyword
basis counts the auto height of a block.

`field-sizing: content` makes an `<input>` (text, search, url, tel, email, password), a `<textarea>`, and a single-line `<select>` as big as what they show,
and they follow it as the player types: an input is as wide as its value (its placeholder while empty, 1px for neither), a textarea has the longest line and one row per
line of its text (`rows` and `cols` are left out; with a `width` or a `max-width` the lines wrap and it grows downward, until `max-height`), a select is as wide as the
option it shows. `width`, `max-width`, and padding apply as they do to any box; the height of an input is still its line.

Does not, and is dropped with a warning:

<!-- check:unsupported -->
`zoom: 2`, `overlay: auto`, `text-box-trim: both`,
`corner-shape: squircle`, `shape-outside: circle(50%)`, `initial-letter: 2`, `shape-margin: 4px`, `width: if(style(--a: 1): 1px; else: 2px)`,
`width: random(1px, 2px)`

Instead: scale with `transform`; reset properties by name. HTML's `command` and `commandfor` do nothing either: use `popovertarget`, or `on:click` with `show_modal()`.

Fixed limits (not settings) that a generated sheet can hit, each with one warning in the console, none a crash: a grid keeps 10000 tracks (so
`repeat(10000, ...)` written twice is 10000, not 20000) and clamps line numbers and spans to +-10000, as Chrome does; a table has 1000 columns;
a condition in `@media`, `@container`, or `@supports` nests 32 parentheses deep, past which it is never true; custom properties refer to each
other 256 deep, past which the chain is invalid; a value made by `var()` has at most 65536 tokens, past which it is invalid; all the sheets
`@import`ed by a page load at most 256 sheets; a `bind:for` reads at most `max_dom_nodes` items. An `an+b` number past the int range counts as
the largest int.

Frameworks run as they are (task 660, `tests/parity/fixtures/frameworks`): the built CSS of Tailwind 4, Open Props, Pico 2, and daisyUI 5 loads with
`<link rel="stylesheet">`, and their button, card, form, navbar, alert, and grid components lay out within 0.5 px of Chrome (24 parity fixtures).
What is dropped is short: other engines' prefixes (`::-moz-*`, `::-ms-*`, as in Chrome), `::part()`, and `corner-shape` (task 784 took in the rest of the list:
`will-change`, `clip: rect()`, `stretch`, and `-webkit-fill-available` sizes, `::details-content`, `::-webkit-details-marker`, `-webkit-focus-ring-color`, `text-rendering`).
`:root, :host` (every Tailwind 4 and Pico sheet starts with it) is valid and
`:host` matches nothing in a page; `:autofill` never matches; `-webkit-font-smoothing`, `text-size-adjust`, `-webkit-tap-highlight-color`, and
`print-color-adjust` are hints with nothing to change here and are not reported. A framework that sets its font through a system stack (`system-ui`)
gets this machine's font, not the same one as Chrome: set `font-family` yourself when widths must match. The tables are in the manual's page on
frameworks; `tests/parity/frameworks_report.mjs` lists what a given sheet drops.

Cascade order, weakest first: the engine's defaults, `HtmlView.stylesheets`, the page's `<link>` and `<style>`, `add_stylesheet_string()`. So
shared sheets in `stylesheets` lose to the page at equal specificity.

A variation class (`button.primary`) has the specificity of a state (`button:disabled`), so whichever comes later wins, and a hover rule of the
variation (`button.primary:hover`) beats the state outright: a disabled primary button then keeps its accent. Write the variation for the enabled
button with a zero-specificity guard, `button.primary:where(:not(:disabled)) { ... }`, as `kits/game_ui/ui_kit/kit.css` does, and the state wins
whatever the order. A gallery run says `NOTE ... draws the same as rest` for a state a page does not style.

Focus rings in a kit you ship: write the ring's rules so a game's plain rule wins. Name the state and one type or class (`button:focus`,
`.ui-credits-scroll:focus-visible`), put any container in front in `:where()` (`:where(.dlg) .dlg-choice:focus`), take the ring's colour and shape from custom
properties (`--ui-focus-ring: none` then hides it) and switch the user agent's outline off with a rule that weighs nothing
(`:where(.ui-screen) :where(button):focus { outline: none; }`), so the game's `:focus-visible { outline: ... }` shows. A game's rule of the same shape wins when its sheet
comes later (a page's `<style>` or `<link>` after the kit's; `add_stylesheet_string()` beats both). Custom properties set on `:root` in a page sheet lose to a
preset the kit adds with `add_stylesheet_string()`: set them on `body`, or in the token file. A rule heavier than the state (`button.danger:focus`, a theme variation) needs
the game's selector to be as heavy. The kit's test `test_a_game_sheet_restyles_every_focus_ring_by_tokens_and_by_plain_selectors` shows the checks (computed `box-shadow`, `outline-style`,
and `outline-offset` under a forced focus).

**Exports from Figma** (Dev Mode CSS, Anima, Builder.io, Locofy, FigmaToCode) load as written, apart from what is above and these: nothing on a
web address is fetched, so Google Fonts links and CDN images draw nothing (save them into the project). Every `http:`, `https:`, or `//`
address in a `<link>`, `@import`, `url()` (backgrounds, borders, masks, list markers, cursors, `@font-face`), `<img>`, `<source>`, `<video>`,
`<audio>`, or `<input type="image">` is reported as `remote-file` by `get_css_warnings()` and in the editor's problems (`html.remote-file`,
`css.remote-file`), once per address; `data:` URIs work and are not reported. Tailwind class output needs a built stylesheet; `leading-trim`, `text-edge`, and
`text-decoration-skip-ink` are dropped. **Design tokens** (`.tokens.json`: Figma variables, Tokens Studio, W3C Design Tokens) come in with
**Project > Tools > Import Design Tokens...** (also on the Tokens tab and in the command palette): `color.accent` becomes `--color-accent`, or
sets `--ui-accent` when the sheet has that and keeps `--color-accent` as its alias; Figma's plain numbers get `px`. Edit the values in the
token source and import again rather than in the sheet, or the next import puts them back. Code: `editor/tokens_import.h`.

## 6. Performance: the rules that matter

Measured on a 1,000-cell grid by `modules/html_ui/tests/edit_costs.gd` (desktop, headless, CPU time of the whole update). Read the ratios,
not the numbers.

| Change | Fixed px cell | Content-sized cell |
| --- | --- | --- |
| Text of one cell | 0.03 ms | 0.8 ms |
| Class that changes only paint (colour, background) | 0.025 ms | 0.025 ms |
| `transform` or `scale` of one cell that already has one | 0.055 ms | 0.055 ms |
| Class that adds or removes a `transform` | 0.46 ms | 0.47 ms |
| Width of one cell | 1.3 ms | 2.0 ms |
| Text of all 1,000 cells | 10 ms | 13 ms |
| Writing the value that is already there | 0.003 ms | 0.003 ms |
| Padding of ten cells, reading each back as it is written | 19 ms | |
| Padding of ten cells, all written, then all read | 3 ms | |
| Text of one cell while a popover, dialog or tooltip is open, or an anchored box shows | 0.05 to 0.09 ms | |

1. **Give whatever changes at runtime a definite px width and height** (slots, bars, counters, panels). It is the largest single win: 25 times
   here. Percentages and `auto` do not count. An edit inside a fixed-size box that is a flex or grid item (one that scrolls or clips, or a
   slot) or has `contain: layout` is laid out from the row it is in up to that box and no further, with every other box in it moved, not
   laid out again, and only what changed is repainted (one row's text in a panel of 150 rows: 2 blocks laid out and 12 boxes damaged, not
   151 and 912). A box without a definite size is not left to the whole page, though: an edit inside a content-sized block
   lays that block out alone first, and when it comes out the same size, with the same baselines and the same min-content and max-content
   widths, nothing above it is touched (one row's text in a list of 2,000 rows under 8 content-sized wrappers: 1 block laid out, not 11, and
   under a tenth of the time). An edit that changes the size (a text that wraps to another line) climbs to the box above as before, so a
   definite size stays the cheapest. It does not apply to a box that floats, sits beside a float, is a table or in columns, or has an
   absolutely positioned box in it, or to a page with sticky, anchored, or top-layer boxes.
   Tables: the cells of a table (not one with `border-collapse: collapse`, which is laid out again whole) that did not change answer from the layout
   cache, so one edited cell of a 30 x 20 table lays out 1 cell, not 600; a `table-layout: fixed` table with a `width` takes its column widths from
   the styles and never measures the text in its cells; a grid whose tracks are fixed (`repeat(8, 64px)`, `grid-auto-rows: 64px`) does not
   measure its items at all, and a track reads only the item sizes its own size functions ask for (`auto` reads the minimum, `max-content` the max-content).
2. **Write, then read.** `get_bounding_rect()` and `get_computed_style()` run the pending pass. When nothing is pending they run none, so reading a
   rectangle every frame (a marker that follows an element) costs the read and no update; before, each read forced a full one on an idle view,
   359 updates in 360 frames on Tuckr's inventory bar.
3. Animate `transform` and `opacity`, never `width`, `top`, or `margin`. An element whose transform alone changes in a frame (a transition, a
   script animation, `set_style("transform", ...)`) is moved in place: its recorded layer takes the new matrix, and neither the display list nor
   the painter records it again. That holds for a leaf element in one plain layer (an `img`, a box with a background, a border radius), with no
   other change on it that frame, and so is an `img` whose `filter` is a chain of blur-free `drop-shadow()`s (an outline), while it only
   translates (a scale or a rotation turns the shadows into a filter group, which is recorded); an element with content in it, any other
   filter, a mask, `opacity` below 1, or a picture drawn at the scale of its layer (an svg) is recorded as before. `get_update_stats().chunks_patched`
   counts the elements moved this way in the last update. A bar is `scaleX()`, a slide is `translate`. Where a class toggles a
   transform, give the resting state one too (`scale: 1`): going from `none` to a value redraws more, and lays out when an absolute or fixed
   box is inside.
   The exception is a bar's fill that a script sets with `set_style("width", ...)` alone: it lays nothing out when the fill is a block (not a flex
   or grid item, not floated) in a parent whose own width does not come from its content, and holds nothing, or one left-aligned line with
   `white-space: nowrap`. With a transition on `width` it is laid out as before.
   The scroll range of the page or panel follows a transform set by a class or a script at once, and an animated one when it ends.
   What is inside a panel that slides, scales or fades, or inside a scroller that scrolls, is not recorded again: the display list keeps every chunk
   below the element when nothing in it reads what changed (its place, the class of its matrix, the opacity it passes down), so the frame
   costs the element's own ops and not the content's (a panel of 12 cells that hold a chunk each: 13 chunks a frame to 1 for a slide, 25 to 1 for a scale or a fade; a scroller of 120 rows that hold chunks: 121 to 1; a culled list of 900 rows: 36 to 5). Content that reads them is recorded as before: a group layer
   (a `filter`, a `mask`, a blend, an `opacity` over overlapping boxes) inside a fading panel, a shader that reads the pointer, `content-visibility: auto`,
   a scale that takes text between the bitmap and MSDF drawing, and a box that is culled on a long page and is culled or shown by the move.
   The same holds for an element with children, with text in it, or on a page that culls: the layer is set in place when the content below it is
   what a build for the new matrix would give (the class of the matrix, the part of the page that shows in it, what the cull would drop), which
   is asked of the chunk with the environment it would have inside the moved layer (a panel of 40 cells slid 8 times: 1 chunk and 3 ops rebuilt a
   step, now none; on a page of 900 rows that culls: 2 chunks and 15 ops, now none). A chunk below it that is to be built again, text that reads
   the class of the matrix, or a rotation that changes that class is recorded as before. A plain layer sets on its item only what changed
   (a transform, the group mode, the modulate): a fade step is 1 call, was 3. A page with no `backdrop-filter` does not look through a rounded clip for one.
   `get_update_stats().chunks_rebuilt` and `ops_rebuilt` count it. A scroller of plain rows (no chunk of their own) is no longer recorded again by a scroll step: the scroll layer and the scrollbars are set in place (306 ops to 2 for 150 plain rows). So is a paint change (a colour, a background, a hover, a border, a decoration) to one row of a plain block list that is one chunk: only that row's ops are written again (802 ops to 4 for a 200 row list). The `PaintCache` counters `box_patches`, `scroll_patches`, and `ops_patched` count them (`ops_rebuilt` includes `ops_patched`). Not set in place, so the chunk is recorded again as before: a text edit (the text box is made new), a change of size, an outline, a page long enough to cull (about 1,500 boxes), and chunks with a filter, mask, 3D, fixed or escaped child, or a backdrop reader.
   Declaring a `transition` or an `animation` costs nothing until one runs. Rows that declare `transition: background-color 0.15s` share one
   style, as they would without it, for as long as a change leaves the properties the transition names alone (a class that changes `cursor`
   or `color` on them restyles them as it would without the declaration, makes no per-element animation record, and copies no style); the
   change that does alter a transitioned property gives that element a style of its own and starts the transition, as before. `transition: all`
   compares only the longhands that can animate. A CSS animation whose keyframes are plain numbers, px, deg, times, `%`, and colours (no `em`,
   `rem`, `calc()`, `var()`, `currentcolor`, or `inherit`) is not built again when something else about its element restyles it, and an
   animation that has ended (`forwards`) or is paused is not ticked until something touches it. `element.animate()` on opacity, colours,
   lengths, `transform`, `translate`, `rotate`, `scale`, filters, shadows and radii is ticked in place, like a CSS animation of them..
   An animated custom property is as cheap. The keyframes of an animated `--name` are kept across restyles when their values are plain (numbers,
   px, `%`, hex colours, no `var()` or `em`). How a pair of values mixes (the syntax of a registered `@property`, or for a `--shader-*` uniform with
   no `@property` the first of number, length, percentage, and colour that both values fit) is worked out once for the pair, not on every frame, and
   a tick compares the new values with the last as tokens, not as text. A `--shader-*` uniform that animates on an element with no element inside
   it and no `::before` or `::after`, and that none of the element's own declarations reads through `var()`, is written into the element's style
   and the element repaints: no style pass (10 elements, 10 restyled a frame, now 0; 840 heap allocations a frame, from 2,370, with another
   custom property beside it that keeps the pass). A uniform on an element with children, a `var()` of it, or an animated custom property
   that is not a uniform beside it still restyles the element every frame. The lists of an animated `transform`, `filter`, `box-shadow`, and
   `text-shadow` are made in one block each tick (10 animated elements: 51 heap allocations a frame, now 41). A scroll-driven animation
   (`animation-timeline: scroll()`, `view()`, a named timeline) finds its scroller once, until the tree, a style, or the layout changes
   (200 rows with a `view()` timeline: 400 ancestors walked each scrolled frame, now 0). A style change that starts no transition or
   animation is one update, not two: the view no longer runs a second, empty update on the next frame (one `set_style()` and eight frames:
   2 updates, now 1; a device switch under 20 prompts: 2, now 1). `update_now()` on a page that has not changed still does nothing, and
   it still sees an input device, a remapped action, or a Theme's variant that changed without telling the view.
4. Notify the narrowest path: `"items[500].n"` took 0.05 ms, `"items"` or `""` 0.35 ms.
5. Style by class, or give equal elements the same `style` text: equal elements share one computed style. 1,000 cells held 0.05 MB of styles
   either way, but 11.8 MB and three times the first layout when each `style` differed (`--i: 1`, `--i: 2`...). An element a script writes to
   with `set_style()` has a style of its own. Sharing has no size cliff: any number of attribute selectors or distinct styles keeps it on (a
   sheet of 300 `[data-k]` rules shares like one of 3), and a full restyle holds one pool of styles, not two (604 distinct styles: 605 alive at
   the peak, 1,208 before).
6. An open popover, tooltip (`title` included) or dialog, or an anchored box, costs nothing extra while the edits elsewhere are inside boxes with
   a definite size (rule 1). An edit that is not, or one inside the popover or its anchor, is a full layout: 7 ms for 1,000 cells, 35 ms for 4,000.
7. Long lists: `bind:virtual="48px"` beside `bind:for` (about 15 rows built for 100,000 items; see Virtual lists in section 4). Fixed-height rows with `content-visibility: auto` and `contain-intrinsic-size` still build every row, so that is for a few hundred.
8. Keep handles in variables rather than query each frame; change things on a signal, not in `_process()`.
9. `filter`, `backdrop-filter`, `mix-blend-mode`, `mask`, 3D transforms, and group `opacity` cost extra GPU passes. A few, not one per row.
   A row of elements with a `filter` that has no blur (colour functions, `drop-shadow()` at blur 0: a 1 px icon outline) draws in about one
   pass, even with other elements between them in paint order (an icon, its count over it, the next icon...) and when their pictures overlap
   (the count over its icon): the engine draws an overlapping picture in a free place of its offscreen buffer, so an outline on every icon
   and count of a bar is cheap (Tuckr's café went from 5 render passes to 3). Elements with the same `filter` and the same size also draw their group in one call, not one each
   (Tuckr's inventory bar went from 68 to 38 draw calls), so give the icons of a row one filter value and one size. A `blur()`, a drop-shadow with a blur radius, `backdrop-filter`, `mask`, and 3D keep a pass each.
   A `filter` or group `opacity` whose picture has no free place in the buffer (one big element over most of the screen, a page under lights) also keeps its own.
   Draw calls: the engine starts a new one at every change of texture. Boxes, borders, shadows, and gradients draw with the texture of the text beside them, so a card of boxes and text in one font and size is
   one draw (200 small cards in views of their own: 400 draws, 1200 as Controls); each more font size or weight in it is one more. A list of rows with a background, a text, and an icon each still switches twice a row. The painter
   therefore draws the ops of a run grouped by texture where their ink does not overlap (a run takes up to eight elements' chunks and 32 ops, so a list of rows costs about three draws for every
   three or four rows and not three a row: 60 rows of a background, a text, and an icon went from 255 to 120 draws in `tests/gpu_paint`), and an empty clip an `<img>` leaves after its picture no longer ends the run. Overlapping
   elements keep their paint order (a text over a box over a text is as many draws as before), and so does anything the painter cannot bound cheaply (a text with a stroke, an effect or a
   vertical flow, a `-godot-stylebox`). The icons of a run are one draw only when they come from one texture: the image atlas (`html_ui/images/atlas`, off by default: no change in draws was measured with it on the list above, only fewer textures) puts every `<img>`
   of at most 64 x 64 px in shared 512 x 512 pages, one upload a page a frame. A picture CSS asks for (`background-image`, `mask`, `border-image`, list markers), a bigger one and one from `res://`
   keeps a texture of its own. `GODOT_HTML_UI_ORDER=0` in the environment turns the ordering off (A/B runs and the pixel tests), `GODOT_HTML_UI_ATLAS=0` the atlas, `GODOT_HTML_UI_TEXT_TEXTURE=0` the sharing of the text's texture (the editor and debug templates read these; a release template ignores them).
   Text: the painter keeps where each plain bitmap glyph is (atlas, rectangle, offset) and adds its quad itself, so a text that changes every frame costs less to record than through `TextServer` (375 ns less a line of a few
   glyphs; about 3% of the update when 200 small views each change a text every frame). MSDF, outlined, effected, vertical, ellipsised, colour and LCD text, and fixed-size bitmap fonts, take the text server's path, with the same
   picture. The table is dropped when any font's cache is cleared or a font is freed, so changing font settings every frame loses the gain. `GODOT_HTML_UI_GLYPH_QUADS=0` turns it off (A/B runs and the pixel tests).
   An outer `box-shadow` is drawn as the frame around the part of its box that hides it, not as a quad under the whole box (the test page of cards with `0 2px 8px` shades 35% of the pixels it did), and the shader
   reads its numbers once a vertex. A `backdrop-filter` or `mix-blend-mode` layer copies its own rectangle of the render target (grown by the blur's reach), not the whole target: three frosted panels no longer
   copy and blur three screens. `GODOT_HTML_UI_SHADOW_RING=0` and `GODOT_HTML_UI_COPY_RECT=0` turn those two off.
   A `blur()` costs texture fetches per pixel it covers, and the number does not grow with the radius: on Mobile and Compatibility 4 to 46, depending on where the radius falls between powers of two (4 and 8 px are among the cheapest, about 10 or fewer; 16 and 32 px about 24; an element that also clips with rounded `overflow: hidden` pays the higher number at every radius), so a full-screen `backdrop-filter: blur()` is the dearest thing on a phone.
   **A `shader()` of your own on the web under Windows** (every browser there turns a Compatibility shader into Direct3D with Microsoft's compiler): do not keep values in a local array that loops inside loops then read by their counter. The compiler unrolls them all, and a program that links in milliseconds on Linux takes minutes (the engine's own blur did, two minutes, until task 809). Work each value out where it is read. The game does not wait for the compile (the element appears when it is done), and a program that fails to link is drawn without its shader.
   A layer drawn through a viewport of its own (`mix-blend-mode`, `isolation`, a group over a projected plane) whose content has no `shader()`, Lottie, canvas, video, or other moving part renders once, then only when something inside it changes
   (a change beside it renders it no more: `viewport_renders_armed` in the painter's stats), and the data texture of a list that outgrows its rows grows in place instead of recording the whole page again. `GODOT_HTML_UI_QUIET_LAYERS=0` and
   `GODOT_HTML_UI_GROW=0` turn those two off (A/B runs and the pixel tests).
   An `overflow: hidden` whose content provably stays inside it (boxes, images, gradients, shadows, and plain upright text; no layer, outline, `text-shadow`, decoration or ellipsis in it, and no other clip that sticks out) is left out altogether: no scissor and no break in the batching, so it draws like `overflow: visible`, with no canvas item and no draw call
   of its own (`idle_scissor_clips` in `get_paint_stats()`, against `scissor_clips`). The clip comes back in the same update when something inside grows past it or the box is resized; that update records the page again, so a box whose content keeps crossing its edge costs more than one that stays on one side. `GODOT_HTML_UI_IDLE_CLIP=0` turns this off. A label may start flush against the box's edge: text that does not fit by the measures of its line is measured by the pixels of its glyphs. That does not apply to text with `letter-spacing` or `word-spacing`, more than 64 glyphs, or a scaled bitmap or colour font: leave those room. A label that once grew past its box is measured by its line from then on, and after eight such labels so is every text of the page.
   A rounded `overflow: hidden` clip whose content is only boxes, text, images, and plain layers (a transform or a fade of items that do not overlap) is no canvas group: its runs are drawn by the ambient variant of the
   painter's shader, which takes each pixel to the clip's space and multiplies the colour by the same coverage the group's mask draw gave (an offscreen pass, a mask draw and a copy of the render target a frame, now none; a scroll layer inside it
   moves with no update, since the clip is placed from the view's transform and the layers above it). The same variant applies a `filter` of colour functions that cannot clamp (`brightness(k <= 1)`, `grayscale`, `saturate(k <= 1)`,
   `contrast(k <= 1)`, `invert`, in any chain: each stage is tried on the corners of the colour cube) to the runs of a flat layer, so a disabled or dimmed state needs no group, and a fade of the number sends a matrix, not a canvas item.
   Anything else in the clip or the filter layer (another clip, a blur, a drop-shadow, a mask, a material, a blend layer, a backdrop-filter, a faded layer that overlaps, a `clip-path`) keeps the group, and so does a view that is not
   the painter's parent (a transition's snapshot, a drag ghost). `get_paint_stats()` has `clip_groups`, `layer_groups`, `canvas_groups`, `offscreen_passes`, `shader_clips`, and `folded_filters`. Where the two differ: a group multiplies the
   picture of everything in it once, a shader multiplies each run, so where two runs overlap on the clip's curved rim the edge pixel has the clip's coverage twice (the same as Chrome, which clips each draw). `GODOT_HTML_UI_SHADER_CLIP=0` and
   `GODOT_HTML_UI_FOLD_FILTER=0` turn them off (A/B runs and the pixel tests).
   **Why a change repainted the page** (task 620). The display list is patched from the last one where it can be, and built whole where it cannot; the painter likewise sets the changed chunks in place or goes the long way. `get_paint_stats()` says which, since the view was made: `incremental_builds` (lists that were patched), `rebuild_reasons` (a dictionary of the lists that were built whole, by reason, every key always there) and `last_rebuild_reason` (the last list's reason, `""` when it was patched), then `replay_reasons` and `last_replay_reason` for the painter (`untouched` and `fast_path` are the cheap ones). Take two reads and subtract, like the other `_total` counters. The reasons an author can cause, and what to do: `full_damage` (layout ran over the whole page: a modal `<dialog>` opening or closing, or a change that dirties most of a big page), `font_size_animating` (a `font-size` transition or animation runs: text is shaped and painted again each frame, animate `transform` or `scale` instead), `shader_pictures` and `shader_picture_needed` (a `shader()` mask, border image or background is on the page, or enters it), `cull_changed` (a page of more than about 1,500 boxes started or stopped scrolling), `fixed_appeared`, `fixed_changed`, and `fixed_descendant` (an element became `position: fixed`, stopped being it, or sits in a box that is painted again), `context_3d_changed`, and `context_3d_detached` (`transform-style: preserve-3d` or a 3D participant came or went), `follow_up_unsettled` (an outline or an escaped box kept moving what it reaches up the tree). The others are the view's own: `no_list` (the first list), `cache_off` (tests), `epoch_changed` (fonts, style sheets, the scale, or something else the cached boxes cannot see changed), `root_changed`, `root_damaged`, `damage_too_large`, `top_layer_changed`, `layer_active_changed`, and `env_unknown`. A page that repaints whole on every change is losing its per-chunk cost: find the reason in the dictionary before looking for the slow element.
   An `<img>` whose `filter` is only `drop-shadow()`s with no blur (the 1 px or 2 px icon outline: four shadows) needs no group at all: it draws as
   the picture again in each shadow's colour, moved by the offsets, under the picture itself (2^n draws for n shadows, 16 quads for the four-shadow outline,
   batched with the page's other images). That holds for a loaded raster image with no border, background, box-shadow, `border-radius`, `mask`, blend mode or
   fade of its own, under no scale or rotation, whose shadows after the first are opaque; anything else (a blur, any colour function but the one below, an `opacity` on the image)
   keeps the group. A `brightness(0)` (exactly 0, and first in the chain: `filter: brightness(0) drop-shadow(...) ...`, a locked icon with an outline) is the one colour function it takes: the picture is drawn as a black silhouette of itself, under no group, and the shadows are taken from that (the cookbook's 14 locked icons). At whole pixel offsets the picture is the group's to rounding; at fractions of a pixel the outline's edge pixels differ a little. The same holds for text: a block whose only content is plain text (one or more text runs of an opaque colour, no
   inline children, `text-shadow`, underline, `-webkit-text-stroke`, or ellipsis) and whose `filter` is such a chain of blur-free drop-shadows (a count with an outline)
   draws its text again in each shadow's colour, moved, under the text, with no group (Tuckr's inventory counts: the café went from 17 groups and 2 draw lists to none and 1).
   The same limits apply (no blur, no fade, no background or border of the element, no `overflow` clip, no scale or rotation), and an element with a
   `<b>` inside its text keeps the group. `GODOT_HTML_UI_IMG_SHADOW=0` in the environment turns the shortcut off for both (the pixel tests compare with it), `=img` for text only (editor and debug templates only; a release template ignores it).
   **A shader effect (`-godot-effect`) costs what a `-godot-material` layer costs**: a canvas group of the element (its box and the room round it, 40 + 2 x 7 px for a 4px glow) and one draw of the effect's shader over it, the group's picture read as `screen_texture`. Glow is 65 reads of the picture a pixel, so it is for a few icons, a card or a label, not a row of fifty; dissolve, shine, and colorize are one read and crt is three. The layer is redrawn when a uniform changes (a transition, an animation), not every frame while it rests. A page of 3D planes keeps its own limits.
   **An outline is `-godot-outline: 1px #000`, not four drop-shadows.** It is inherited (set it on a bar and every icon and count in it is outlined), takes a width and a colour in either order (the colour defaults to `currentcolor`), and animates in width and colour (`transition: -godot-outline 0.2s`; from `none` the ring grows from nothing). It needs none of the conditions above: text gets a stroke of twice the width under its fill (the same text server stroke as `-webkit-text-stroke` with `paint-order: stroke fill`, so it holds under a scale, a blur, a fade or a `<b>` inside), and an `<img>`, `<canvas>`, or `<video>` picture is drawn again as silhouettes in the outline's colour at points on a ring round it (8 draws at 1 px, 12 at 2 px, 20 at 3 px and 24 plus an inner ring of 12 from 4 px, all batched with the picture's own draw, no group, no shader; a `filter`, `opacity`, or `transform` on the image does not matter). Costs: 1 px is 8 extra quads per image, so on a picture that is nothing but an icon the four-shadow special case's 16 is halved; the count grows with the width, so keep it to a few pixels. Limits: an outline of a colour with alpha below 1 shows denser on a picture where the copies overlap (text is exact), an SVG picture (`<img src=x.svg>`, an inline `<svg>`), and a CSS background image are not outlined, and where the author gives text a `-webkit-text-stroke` that stroke wins.
   A blur of exactly 8 or 12 px, where the shader changes mip level, draws as evenly as any other on every renderer (no stripes).
10. `display: none` costs nearly nothing, so keep hidden panels in the page.
11. A page with `@font-face` rules can be made as often as you like: a new view that registers the same faces (same family, weight, style,
    unicode-range and font object, in the same order) keeps every font the other views resolved. A two-element page made 100 times costs
    0.2 ms a view (7.5 ms before, from the font lookups every view then repeated), and leaves no fonts behind in the long-lived views. A view
    whose rules differ from the last one registered no longer makes the others start over: what was resolved against each list of faces is
    kept for as long as a view holds that list (up to 16 lists), and a view puts its own faces back before it lays out or draws, so two pages
    with different `@font-face` rules each keep their own fonts, line metrics, and shaped text when the other edits its style sheet.
    A font file is read, hashed and its tables read once, not once per view or per style: the files of sandboxed pages are shared between
    views by path (checked against the file's date and size), a WOFF2 file's head, hhea, and OS/2 tables are read once for the life of the
    file, the font key hashes each file's bytes once however many chains use it, and a style remembers the font it resolved to.
    A `ch` length measures the advance of "0" at a small size for a face the page loaded (no 2 to 4 MiB glyph atlas for it).
    A style sheet that is a file (a `<link>` or a `stylesheets` entry) is likewise checked and expanded once for the whole process, not once
    per view: a second view takes the first one's expansion of each rule. `<style>` text and `add_stylesheet_string()` are shared by their
    text: views with the same text parse it once and, on the same page path, read one index, so identical cards cost little for their CSS.
    Editing one view's `<style>` gives that view its own copy and changes no other. A theme in a `.css` file is still the cheapest.
    Views that link the same files, in the same order, share more than that: the first
    one indexes the rules (the lookup tables, the sharing leaves and the invalidation sets), and every later one reads that index instead of
    making its own. It is kept per set of sheets and their revision, so a sheet that is edited or hot reloaded is indexed again and a view
    is never served the old text. A page with a sheet with a media query,
    `@layer`, `@scope`, `@container` or `@counter-style`, or an `@import` that has a condition, keeps an index of its own, as before. A view that is resized, or that enters a tree at another size, keeps its rule index
    unless a media query in its sheets reads the size: a `vh` or `vw` in a value only restyles. On Tuckr's two-element ghost the style stage of
    its first update went from 138 to 113 us (median of four interleaved runs).
    A resize is an ordinary change since task 687: the elements that read the size (a `vw`, `vh`, `vmin`, `vmax` or `env()` value, or a media
    query that now answers differently) are restyled and nothing else, a media query that still gives the answer it gave costs no restyle
    and no new rule index, a box with a width of its own in `px` is not laid out again when its parent gets wider or narrower, and the
    display list keeps every chunk that does not read the size of the view. On a page of 2,000 elements a width step with no unit that reads
    the size lays out 3 boxes, not 1,003, and a height step builds 7 chunks, not 190. A tooltip anchored with `anchor-name` is placed again on
    a scroll only when what it was placed by moved (its anchor, its containing block, the view), not each of fifty at every scroll.
12. A view that is hidden (`visible = false` on it or an ancestor) costs nothing per change: while it is not shown it flushes no bindings and
    runs no style, layout or paint, so a closed cookbook or inventory can stay in the tree and keep its `notify_changed()` calls. The first
    frame after it is shown catches up. `update_now()` still brings it up to date while hidden, so call it before reading a hidden view's
    elements (`get_element_by_id()`, `query_selector()`, `get_bounding_rect()` see the page as of its last update). A 32-row bound list
    cost 0.35 ms of CPU per change while hidden (9,240 binding evaluations over 1,500 changes) and now none (66). Pages that hide a panel
    with CSS (`display: none`) are not this case: the view is shown, so a change to the model still flushes their bindings, rows included.
13. A page's first update costs what no later one does: the style sheets are parsed, the fonts opened, the painter's shaders compiled. Tuckr's
    menu on the web was 106 ms (median of five, a shared PC) and is 89 now. Most of it was the first line of text measuring each font:
    it copied the theme's default font (opening a WOFF2 twice) and loaded the outlines of `x` and `H` and the advance of `0` for every
    font size. Now a font is measured once, its glyph measurements (`ex`, `cap` and `ch` units, `vertical-align: middle`) are taken when a
    style uses one, and a copy of a font nothing has drawn with opens no face. On a build without worker threads (a web export without thread
    support) the first layout of a view also waits for its `@font-face` files, which load on the main thread there anyway, so a page is laid
    out once in its own font instead of in the fallback first. Where there are threads the first frame still goes on without a face, and the
    text that wants it is laid out again when it arrives. What is left of that first update on the web (about 60 ms for Tuckr's menu, from
    about 85) is mostly code running for the first time: the browser compiles each WebAssembly function whole on its first call, about
    3.5 ms per 100 KB, so a function that is big pays for all of it however little of it runs. The web templates are linked with
    `--one-caller-inline-max-function-size=500` (`platform/web/detect.py`), because Binaryen used to fold every function with one caller
    into it: `HtmlView::_update_once` was 100 KB of wasm, the property switch behind every declaration 93 KB. That is worth about 20 ms of
    the first update (layout 26 to 16 ms, style 22 to 16). The web release template also compiles the module with `-Oz` instead of `-Os`
    (`html_ui_size_opt`, on by default): a fifth less code (3.5 to 2.6 MB of wasm, so 1.8 to 1.5 MB of the download) and about 6 ms less compile
    in that first update, with no change to the steady frame cost. A game that needs less can leave parts out of its template
    (`html_ui_tester=no`, `html_ui_3d=no`, `html_ui_video_controls=no`, `html_ui_hyphenation=no`, `lottie=no`, `html_ui_input_glyphs=no`: 0.21 MB of
    15.6 MB gzipped together; `webgpu_notes/guide/building.md`). A page that uses a part its template lacks gets one console message, not a
    crash: say so to the author instead of working around it, and do not use `HtmlUITester`, `HtmlView3D`, or `HtmlPointer3D` in a game built that way.
    The user-agent style sheet's parse and index (about 18 ms once per process) is
    read back from a build-time snapshot instead (about 5 ms). What is left is the painter's shaders (`painter_simple` for plain boxes and text; `painter_full` is made by the first run with a shadow, a gradient or a dashed
    border, see rule 14). A baked web export (`shader_baker/enabled`)
    skips their parse and GLSL generation: the pack holds the compile's results (`res://.godot/shader_compile_cache.bin`, found by the
    shader's text and the shader toolchain id, so a template whose compiler differs from the editor's compiles as before), which took
    the shaders from about 14 ms to 7 ms on Tuckr's menu (what is left is creating the WebGPU shader: the WGSL text scans and
    `createBindGroupLayout`). An unbaked export, a template older than its editor and the desktop still compile the text.
    The bake covers the colour vision filter too, so turning `color_vision` on in a baked web export does not compile (about
    160 ms before, on an RTX 4080). It covers your own `.gdshader` files too (`shader()`, `-godot-material: url(x.gdshader)`; about
    150 ms each at first use before), when a project file writes the path: in a stylesheet or page, or in a script or scene
    beside `godot-material`, `godotMaterial`, or `shader(url`. A path built at run time (`"res://fx_%d.gdshader" % n`) or CSS
    fetched at run time is not seen, so that shader compiles when first drawn; a `ShaderMaterial` saved as `.tres` is baked anyway.

14. Memory (task 526, native Vulkan, Tuckr's café with ten views, then the bench's flying ghosts and twelve customers: live heap 262 MB
    against 220 MB for the same game as Controls; 238 MB now). The process pays once for each painter shader: six canvas variants of a long
    fragment program in the driver, about 11 MB of heap for `painter_full`, about 2 MB each for `painter_simple` and the filter shader. Each
    is made by the first run that needs it, so a page of plain boxes and text never pays for `painter_full`, and the first frame with a
    shadow, a gradient, or a dashed border pays its compile (the filter shader already worked that way). An empty `HtmlView` holds about 18 KB of heap (it was 75 KB until task 694: its style
    engine carried 58 KB of scratch styles and a cascade, which the threads share now), and a one-element HUD about 140 KB once it has been
    updated (it was 160 KB until task 738: the body no longer keeps a second copy of its style for siblings it cannot have, and the layout trees share one
    initial containing block style), most of that its computed styles (about 6 KB each, one per element), boxes (about 1.1 KB each), and the painter's 16 KB
    texture of ops; a display item is 232 bytes, and a chunk of a few ops is two heap blocks (task 714); shaped paragraphs nobody shows any more are kept for the
    next layout by an estimated size (2 MiB, or twice what the views held at the most), not by count: a counter that changes every frame
    used to leave 4,096 shaped texts behind, 12 MB. Several fonts that name the same system font share its bytes.
    Lines cut from a paragraph are kept with it (a layout at another width that breaks in the same places, and every row with the same
    text, cuts none), a counter whose digits change writes them into its own shaped text instead of making a copy, a text that is new only in its digits (a row that took another
number) is shown by the glyphs of one shaped before instead of being shaped, and a text next to an
    icon or other atomic inline is shaped once for every row, whatever the icon's size. A paragraph of text and inline boxes (no float,
    atomic inline, ruby, bidi text, `::first-line`, justified or balanced lines) that is laid out at another width and breaks into the lines it
    had keeps them: its lines and fragments are moved, not made again (`ParagraphKeep`, `keep_paragraph()`), and the arrays a paragraph and its
    lines fill are kept by the layout engine and cleared, not allocated each time. `HtmlUI::text_work()` counts the shapings, cut
    lines, in-place digit writes, locale lookups, and the paragraphs broken and kept, for a test that must show a page does none of them.
    A `TextFragment` is 56 bytes (88 before): the fields only ruby, vertical text, `text-combine-upright`, `text-overflow`, and `::first-line`
    set (`combine_scale`, `alpha_baseline`, `inset`, `unclipped_width`, `style`) sit in a record a fragment points to when it has one, and are
    read and set through accessors (`f.inset()`, `f.set_inset()`); a `static_assert` holds the size, so a new field that most fragments leave at
    its default goes in `TextFragmentRare`. A line cut from a paragraph no longer gets a HarfBuzz buffer or a script iterator (both are made
    when something shapes it). (Tasks 706, 707, and 710.)

15. Events (task 721): the view builds a DOM event only when something could see it: a listener of that type on any element, an `on:<type>`
    attribute anywhere in the page, or a connection to `HtmlView.html_event`. Before, only the mouse path asked; `scroll`, `scrollend`,
    `wheel`, the four focus events, touch pointer events, gestures, `holdprogress`, the typewriter's events, `timeupdate`, and the
    transition and animation events were built and walked through every ancestor on a page that listened for none of them (a scroll box
    on touch built about two events a step; a hold, one a frame). Now such an event costs a hash look-up. Nothing changes for a page that
    listens: add the listener, the `on:` attribute, or the `html_event` connection and the events come as before, and
    `HtmlElement.dispatch_event()` always dispatches what you give it. A handler's receiver and arguments (`on:click="pick(item.id, $index)"`)
    are compiled once per handler and row, not on every event: 100 clicks on one row compiled 400 expressions and now compile the first
    one's. Each call also works out once, per receiver, whether the event goes after the arguments (it used to read the method's
    parameter list on every call). A script reloaded with another argument count is seen at once; one reloaded with the same count and a
    different parameter type is seen when the object's script instance is made again.

16. Pictures on the web without threads (task 740): a web export without thread support has no worker threads, so the engine decoded each
    `png`, `jpg`, and `webp` of a page on the main thread, in 2 ms slices. A page of 40 pictures (10 of them 1024 x 1024) spent about
    100 ms of its first frames on that. Now the browser decodes them: the file's bytes go to a worker, `createImageBitmap` decodes them on
    the browser's threads, WebGL hands the pixels back unpremultiplied, and the main thread only copies them in (the pixels are exactly the
    engine decoder's, translucent ones included). Nothing changes in how a page is written; `html_ui/images/web_decode` (on) turns it off.
    A picture the engine imports (a `.ctex`: every `res://` picture that has an `.import` file) goes to the browser as well (task 741):
    the importer stores a lossless or lossy picture as a PNG or WebP stream (one more for each mipmap level), the browser decodes the
    streams together, and the engine converts the result to the image format of the `.ctex` header, which is all its own loader does
    after decoding (sRGB packing, the normal map handling, the alpha border, and the rest are baked into the streams by the import). The
    pixels are the engine's own. A VRAM compressed (`s3tc`, `etc2`, `astc`, `bptc`, Basis Universal) or uncompressed `.ctex` is not a
    picture file inside and stays with the engine, as does a texture the game has loaded already (the engine reuses it with no decode).
    Such a picture is not the game's shared `CompressedTexture2D` but a texture of the page's own, so a picture that the page and a script
    both use is held twice. A synchronous request (`update_now()`) cannot wait for the worker, so it decodes that picture itself.

17. Write numbers, colours and pairs as values, not as text (task 690): `el.css.set_value("width", 120.0)`, `el.css:opacity = 0.5` and a Tween on
    `"css:width"`, `"css:opacity"`, `"css:translate"` or `"css:background-color"` hand the engine the number, the `Color`, or the `Vector2`. Where the
    element's `style` already has that property in that form (a number with the unit the property takes, `rgba(r, g, b, a)`, a pair of px), the number
    goes into the style as it is: no CSS text is made of it, none is tokenised, and the text of the `style` attribute is made only when something reads
    it (`get_attribute("style")`, `get_style()`, `outer_html`, a rule such as `[style*="..."]`, devtools). A write of 30 widths made 90 tokeniser runs,
    180 tokens, 60 validity checks, and 30 style texts; it now makes none. The first write of a property, or one that changes its form (a `0` after a
    length, `rgb()` or a name for a colour, an `!important`), is made through text as before, and so is `set_style("width", "120px")`; both give the same
    style, text, and picture. Write in one form (`px` numbers, `rgba` colours): author the starting value in the page's `style` in the same form
    (`style="width:10px"`, `style="color:rgba(0, 0, 0, 1)"`). A number is rounded to 6 significant digits, as its text always was.

18. A length in `ch`, `ex`, or `cap` is the font's own measure, so it follows the font that is really used (task 736). A page whose `@font-face` face arrives
    after its first style (or in the first update, where the style is worked out before the faces are registered) gets those lengths again from the face
    that arrived: only the elements whose style read such a unit are restyled (`get_update_stats()["restyled_elements"]`), the rest of the page keeps its
    styles. `ic` is the font size here, whatever the font, so it never changes.
19. Panels in the world and the screen reader (task 727): an `HtmlView3D` remembers the last ray it was tested with, so one mouse event over eight stacked
    panels tests each surface once (43 ray tests to 8) and a `HtmlPointer3D` that has not moved tests none (17 to 0); a moved, resized, or turned panel is tested
    again. The accessibility tree of a view is made when a screen reader or `get_accessibility_tree()` first asks, so a view nobody reads aloud carries no tree, and
    a rebuild moves it into place instead of copying it (902 nodes: 34,114 heap blocks to 9,760, 45,385 attribute name lookups to 601). The `html_ui/input/device_switch/*`
    settings are read once and again when the project settings change (a change made while running counts from the end of that frame).

Measure with `view.get_update_stats()`: `total` and the stage times are microseconds; `full_layout`, `relaid_boxes`, and `restyled_elements` say why. `blocks_laid_out_total` counts the boxes laid out since the view was made (take two reads and subtract), `shift_calls_total`, and `shift_boxes_total` count the moves that place boxes and the boxes they visited (a box is visited once for each ancestor that places it), `restyled_elements_total` the elements restyled, `sheet_rebuilds` the times the page's style sheets were collected again (each restyles every element: a view transition no longer causes one, and neither does an edit of one sheet or a theme value: `sheet_edits` counts those), `boxes_built_total` and `boxes_dropped_total` count the boxes the builder made (and made, then dropped) since the view was made, `white_space_skipped_total` the white space between tags that got no box, `geometry_keeps` the elements that kept their boxes for a change of size, margin, padding, border width, gap or flex factor, and `child_batches` the parents whose several changed children were each handled alone. and `soft_region_layouts` counts the edits a content-sized box held by itself (rule 1). `incremental_bails` counts the layouts that started as partial ones, gave up and ran over the whole page, and `incremental_bail_reasons` says why (a count per reason, such as `collapsed_tables` or `counters`; the class reference lists them all). `not_retained` includes a page's first layout, so take two reads and subtract.
A class, an id, or an attribute change restyles only the elements a selector can reach from that name (Chrome's invalidation sets): with `.dark .card` in a sheet, adding `dark` to an element restyles the `.card` elements below it and nothing else, and with no rule that names `dark` it restyles that one element. A hover, focus, or active flip restyles the element only if some rule has that state on a selector that can match it, and a write to `title`, `tabindex`, `role`, `aria-*`, or `data-*` (not `data-godot-*`) only if some rule names that attribute. So `restyled_elements` counts elements whose rules were read again, not the subtree under the change. Keep the last compound of a rule that depends on a class or state a class, an id or a tag (`.dark .card`, not `.dark *` or `.dark :not(.x)`): a rule whose last compound names nothing makes every change of the names before it reach every element below. The engine test hooks `get_style_walk_children()` (children whose style the walk read) and `Dom::get_dirty_ancestor_steps()` (steps a dirty mark climbed) count the work.
Putting a child into a list or taking one out restyles only the siblings a rule can see that from: `:first-child` and `+` the next one, `:last-child`, and `:only-child` the one before, `:nth-child()`, `:first-of-type`, and `~` the ones after it (and only those the rule's last compound names: `li:nth-child(odd)` leaves a `<p>` alone), `:empty` the parent. A sheet with no such rule restyles none of them: taking the first of 500 rows out restyles 0 of the other 499 (it was 499), and 200 rows of 4 elements added in one frame restyle the new elements and not the page. Rules that count from the end (`:nth-last-child()`, `:last-of-type`) still restyle every child of that list. An element you build (`create_element` and its attributes) logs nothing for the style engine until it is in the page.
Rule matching tries a rule only on the elements it can match: a rule whose last compound is `:is(.a, .b)`, a nested `&:hover` or `[hidden]` is found by the names it needs, and an element no `::before`, `::after`, `::first-line`, or other pseudo-element rule can name is not cascaded for them (a page of plain `div`s and `span`s tries about 2 rules per element from the built-in sheet where it tried 20, and none for a pseudo-element where it tried 8 to 30).
On a page of 256 elements or more, a declared value that means the same to every element is parsed once, when its rule is indexed, and copied into each element's style: keywords, `px`, `%` and other absolute lengths, numbers, literal colours (hex, `rgb()`, named), and lists of them (`box-shadow` with its colour, `transition`, `font-family`, `transform`, gradients, grid tracks). A value that reads the element (`em`, `rem`, `vw`, `calc()` with those, `currentcolor`, a system colour, `var()`, `url()`, a `box-shadow` with no colour, and the properties `font-size`, `font-weight`, `text-align`, `float`, `clear`, logical ones, and the `transition-*`, `animation-*`, `background-*` (but not `background-color`) and `mask-*` lists) is parsed for each element it reaches, as before; `StyleEngine`'s `css_longhand_parse_count()` counts the parses. For a long list this makes a class that sets many properties cost its distinct values, not one parse per element. Only the longhands a rule declares are looked at for each element. `:has(.x)` on nested anchors (a tree of folders or menus) and `:nth-child(n of S)` over a long list read what is below, or the list, once for the whole style update, not once for each anchor or each item.
If `full_layout` is true on a small edit, look for rule 1 or 6. `update_budget_ms` (1000) freezes the page at its last frame when one update
overruns; `is_update_suspended()` tells you.

**An idle view costs next to nothing.** A view with nothing changed and nothing timed runs no per-frame work (before 25 December it was
about 1 us a view a frame natively and 3.5 us on the web), so many small views are fine. A view that has been
given no page yet is as cheap (before 29 December it updated every frame). These keep a view working every frame, so keep
them to the views that need them: a focused element or a modal dialog, a running CSS or Lottie animation or a video, `bind_poll` (and, in a
debug build, any binding, for the unnotified-change warning), text effects and typewriters, `<godot-input>` prompts, a virtual cursor or player focus, an HDR 2D
viewport, and a screen reader.
After 8 frames with nothing to do a view also leaves the process list (`is_processing_internal()` is false); one check after each
frame's processing runs the update of a changed one in the same frame, so there is nothing to call. With 64 or more sleeping views
only a half of them is looked at each frame, and from 128 one in 32 (a quarter for four frames after any item's `material` or `light_mask` is set):
a change to the page, the model, the size, or the focus still shows in the same frame, but a `material` or `light_mask` set on the view
or on a parent can take up to 4 frames. The project
setting `html_ui/performance/idle_views_sleep` (default on) turns it off.
That is the page's own work. The engine still draws the page every frame, as it does any canvas: its draw calls and its pixels stay.
On WebGPU the canvas data of a frame that is the same as the last is not uploaded again (31 December), which leaves 256 bytes a draw
call. A box that is only a border (a guide, a selection frame) draws its ring and not the empty middle, unless it is inside a
transformed or half transparent layer, so a frame laid over a picture costs what its border covers.
What changes often on a page is drawn in canvas items of its own, so that its neighbours are not recorded again with it. When such a
page has slept for a second they are joined again, once, so a page that was busy ends up with about the draw calls of a fresh one (`items` in
`get_paint_stats()`); this needs the sleep above.

### Known cliffs (not fixed yet)

Each costs nothing on the 1,000-cell pages measured above and a lot on the page that hits it. Each names the board task that fixes it:
delete the line when that task lands.

- **CSS counters** (`counter-increment`, `counter()`, `counters()`, and the numbers of an `<ol>`). A row put in, hidden, or taken out of a counted
  list, a row added to a bare `<ol>`, and two rows in a frame rebuild only the rows that show a changed number; the rest keep their boxes.
  What is left: every row after the change shows a new number, so a row in the first half of a long list is a full layout of the page (2,000
  rows: 20 to 35 ms). A reset or `counter-set` of the name, a `value` attribute, a nested list, `contain: style` or a reader outside the list's
  own box (a footer that shows `counter(n)`) lay out the whole page, as does a reversed counter. Write instead: print the number from the model
  (`{{ i + 1 }}` in a `bind:for` with `item, i in list`) on any page that changes while it is shown. Tasks 630, 789.
- **`:has()` over a very large subtree.** `body:has(.x)` walks the page each time something reaches it (anchors that nest
  share their answers within a pass since task 735). One match gives up after 50,000 steps: it is then no match (`:not(:has(.x))` too) and the console says
  so once. Write instead: set a class where the data is known (`bind:class.<name>`) and select on that. Task 735.
- **Making an `HtmlView` during play** (damage numbers, name tags, ghosts). Each new view repeats the parse, DOM, cascade, boxes, display list
  and its own ops texture and materials: 1,310 microseconds on the main thread for Tuckr's flying ghosts against 997 for the same thing in
  Controls (31% behind). Write instead: one view with a `bind:for` row per figure, or keep spare views hidden (`visible = false`, rule 12) and
  reuse them. Task 625.
- **A list of thousands of rows.** Every row is a DOM node (about 14 KB each, 200,000 at most). `content-visibility: auto` skips the layout and
  paint of rows off screen but they still exist. Write instead: page the list or keep what is shown to a few hundred rows. Task 631.
- **Content-sized things that change** (rule 1): a size change climbs the tree until a box with a definite px size stops it; Control stops at
  the first parent whose size did not change. Rule 1 stays until task 623 lands.

## 7. Recipes

**Screens.** The stack handles focus memory, inert layers below and back (Escape, pad B, Android back). The stack itself takes no mouse input
(`mouse_filter` is Ignore), only its screens do, so a full-rect stack with no screens on it never blocks the game under it (set nothing on it), and a popped
screen takes no mouse while it fades out. A key that closes the last screen is released as usual: the next press of it is seen.

```gdscript res://ui/screens_demo.gd
extends Control

const Shop := preload("res://ui/shop.gd")

var stack := HtmlScreenStack.new()


func _ready() -> void:
	add_child(stack)
	stack.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	stack.screen_popped.connect(func(_screen: HtmlView, result: Variant) -> void: print("closed with ", result))
	stack.back_requested.connect(func(_screen: HtmlView) -> void: print("back on the first screen"))
	stack.push(Shop.new())  # an HtmlView, HtmlDocument, path of a page or component tag


func open_shop() -> void:
	var shop := Shop.new()
	shop.left_shop.connect(stack.pop.bind("left"))
	stack.push(shop)  # {"blocks_input": false} for an overlay; {"hide_below": false} to keep the screens under a full-screen one running (a misspelt key is warned about)
```

A screen that takes input and paints an opaque page (`html` or `body` with a solid `background`, not faded, upright) over the whole stack hides the screens under it once its enter transition is over: they are not drawn, updated, or ticked (a CSS animation or a timer in a HUD under a full-screen pause menu stops) until it is popped. Say `{"hide_below": false}` when something under it must keep running, or `{"hide_below": true}` to hide below a screen that is not opaque.

Animate them in CSS: `html { transition: opacity 0.2s } html.-godot-screen-entering, html.-godot-screen-leaving { opacity: 0 }`.

A screen is an ordinary node: `stack.get_top().free()` (or `queue_free()`) takes it off the stack with no `screen_popped`, and the screen under
it is the top and active again next frame. A handler may `push`, `pop`, `clear`, or free screens while the stack is routing an action or firing
`screen-leave`, `screen-enter`, or `screen_removed`; the stack goes on with the screens that are left.

**Drawing in an element** (a graph, a radial meter, a minimap, a cooldown sweep). `element.on_draw(callable)` gives the element a callback that is called with an
`HtmlDrawContext`, which has `CanvasItem`'s calls (`draw_line` `draw_polyline` `draw_arc` `draw_circle` `draw_rect` `draw_colored_polygon` `draw_texture`
`draw_string` `draw_set_transform` and more). The origin is the top left of the element's border box and `d.get_size()` is its size, so draw from that, not from
numbers. The drawing is over the element's background and under its border, text and children, in the page's own order, so a later `z-index` covers it and a
rounded `overflow: hidden` around it cuts it. When your state changes call `element.queue_draw()`: only that element is built again (the painter may call a neighbour's callback in the same pass, so a callback draws the same picture for the same state). The callback must draw
what the state is and change nothing in the page (as `_draw()` does). A `<godot-slot>` is still the way to put a whole Control (a viewport, a 3D view) in the page.

```gdscript
func _ready() -> void:
	meter = view.get_element_by_id("meter")  # <div id="meter" style="width:96px; height:96px"></div>
	meter.on_draw(func(d: HtmlDrawContext) -> void:
		var c := d.get_size() / 2.0
		d.draw_arc(c, 40.0, 0.0, TAU, 48, Color(1, 1, 1, 0.2), 8.0, true)
		d.draw_arc(c, 40.0, -PI / 2, -PI / 2 + TAU * fill, 48, Color.ORANGE, 8.0, true))

func set_fill(v: float) -> void:
	fill = v
	meter.queue_draw()
```

**Tooltip or popup at an element.** `<button popovertarget="m" style="anchor-name: --m">` with `<div id="m" popover>` and
`#m { position-anchor: --m; position-area: bottom; position-try-fallbacks: flip-block; margin: 0 }`. From script: `el.show_popover(source)`.

**A popup that is bigger than its view.** A small HUD view or a view in a layout does not cut its popups off: the list of a `<select>`, a date or colour picker, the
validation bubble, the context menu of a field, a `title` tooltip and any `popover` with `position-anchor` or `position-area` (every menu of section 7) are laid out
against the viewport the view is in (the window, or the `SubViewport`; never less than the view itself) instead of the view, and flip and clamp at the screen's edge. Write nothing for it.
`-godot-layer: viewport | view | auto` on an element decides for that one (`auto`, the default, is the rule above; a `dialog`, a popover with no anchor, and a
fullscreen element stay in the view, as `view` does); `HtmlView.popups_leave_view = false` keeps all of them in the view. While one is open the view's own clip is off and the
page is clipped to the view by the paint; the pointer reaches the view over the popup (`has_point()` is true there, in the view's own coordinates), and a press elsewhere on the
game closes the popups. An ancestor `Control` that clips (a `ScrollContainer`) still cuts the popup, a turned or skewed view keeps its popups inside, and a view in a `SubViewport`
(an `HtmlView3D`'s too) has that for its viewport. The accessibility tree holds the popup as before, with bounds past the view's edge. Moving the view or resizing the viewport
while a popup is open lays the popup out again, a full layout of the page: leave the view still while it is open when the page is big.

**Colour with opacity, a save path, a folder.** `<input type="color" alpha value="#ff000080">` adds an opacity slider (a chequerboard under it) to the colour
picker, and its value is `#rrggbbaa` (a plain `<input type="color">` stays `#rrggbb`, and a value of the wrong length is black). Home and End step the opacity by a
twentieth while the picker is open. `colorspace="display-p3"` writes the value as `color(display-p3 r g b)` (with ` / a` when `alpha` is there) and paints the
swatch in that space; the picker's area and hue bar are still drawn in sRGB. The picker has no eyedropper: the engine has no screen read cheap enough to ask a
page for one. `<input type="file" file-mode="save">` opens the system's save dialog (a path that need not exist, handed to the page as `files[0]`, the field's
button reads "Save As"), `file-mode="folder"` or the browsers' `webkitdirectory` opens a folder dialog and the field holds **the folder's path** (a browser holds the
files inside it: here the game lists them). `file-mode="open"` is the default; `accept` filters a save dialog too. A page that connects
`HtmlView.file_dialog_requested` gets all three and reads `element.get_attribute("file-mode")` to tell them apart; on the web only that handler can answer a save
or a folder (a browser has no such chooser to open). **A sandboxed page** (`sandbox = true`) is given a path from a file input only inside its `allowed_roots`: the
dialog starts in the first root, and a path picked outside them, dropped on the field or named in the page's own `set_files()` call is refused with a console line
(a game script's `set_files()` on a sandboxed view is checked the same way; the roots may be `res://`, `user://` or file system folders, and a path with `..` or a
longer name that merely starts like a root is outside). Not built, and what to do instead: a code editor (line numbers, highlighting, search) and a graph editor are a
`<godot-slot>` hosting a `CodeEdit` or a `GraphEdit` Control (section 4); `contenteditable` only gives an element focus and the `textbox` role, with no caret or typing
(rich text editing is an editing engine, `DESIGN.md` "contenteditable (not built)"), so use a `<textarea>` or a slotted `TextEdit`.

**Tabs, split panes, and menus: write the roles, write no script.** The engine gives them the keyboard, pad, and pointer rules of the ARIA authoring
practices and keeps the attributes in step; a page restyles them with the attribute selectors it already has (`[aria-selected=true]`,
`[aria-checked=true]`, `[role=separator]:focus-visible`).
- **Tabs.** `role="tablist"` holding `role="tab"` children, and the panels as `role="tabpanel"`, joined by `aria-controls` on the tab (or `aria-labelledby` on the
  panel, or by position when the panels follow the list as its siblings). Left and Right (Up and Down for `aria-orientation="vertical"`), Home and End move to
  a tab and select it; `data-activation="manual"` on the list only moves the focus and Enter or Space selects. Pad shoulder buttons and Ctrl+Page Up and
  Page Down change tab from the list, from its panels, and from the rest of the page when it has one tab list. The engine writes `aria-selected`, a roving
  `tabindex` (the selected tab is the one tab stop) and `hidden` on the panels, at load and on every change; write `hidden` on the other panels in the
  markup too, so the first frame is right when the list is made by script. A tab list with no `aria-selected` tab starts on its first tab. Tabs that
  are only a filter need no panels. A `change` event on the **tab list** comes first: it does not bubble, is cancelable, and carries the tab in
  `event.related_target`, its index in `event.detail` and `new_value`, the old index in `old_value`. `el.click()` on a tab selects it from script.
- **Split pane.** Put a focusable `role="separator"` between two children of a flex container: `<div class="split"><div id="left"></div><div role="separator"
  tabindex="0" aria-orientation="vertical" aria-valuenow="30" aria-valuemin="10" aria-valuemax="80"></div><div id="right" style="flex:1; min-width:0"></div></div>`.
  The pane before the separator (or the one `aria-controls` names) is the one it sizes, as a percentage of the container (`aria-valuenow`, kept true);
  the other pane should flex. The panes' own `min-width`, `max-width` (or the heights) hold. Mouse and touch drag it (give it `touch-action: none`, the
  user agent does), arrows along its axis step by `data-step` percent (5), Home and End go to the limits, Enter collapses and restores. A pad **grabs** it with A
  (`data-grabbed="true"`, style it), the D-pad then resizes, A or B lets go; until grabbed the pad's directions move the focus as ever.
  `data-persist="name"` keeps the size in `user://html_ui_splits.cfg` between runs. `aria-orientation` also gives the cursor; without it the
  direction follows the container's `flex-direction`. A cancelable `change` on the separator comes before every size (`old_value`, `new_value`: percent). Use `box-sizing: border-box` on the pane.
- **Menus.** `role="menubar"` holds `role="menuitem"` buttons; an item with `popovertarget` and `aria-haspopup="menu"` opens a `<div role="menu" popover>`, which holds
  `menuitem`, `menuitemcheckbox`, and `menuitemradio` items (a radio group ends at an `<hr>` or `role="separator"`) and further menu popovers for submenus.
  Placement is built in (below the item, a submenu beside it, flipped when there is no room; restyle with `position-area`; the submenu has `data-godot-submenu`).
  Keys: Down or Enter opens a menu on its first item, Up on its last; Up, Down, Home, End, and type-ahead move over the items (disabled ones, `aria-disabled="true"`,
  are skipped); Right opens a submenu, or goes to the next menu of the bar; Left closes a submenu, or goes to the previous menu of the bar; Enter and Space choose; Escape
  (pad B) closes one level and gives the focus back to the item that opened it; Tab closes the menus. The pointer opens a menu and moves the focus over its items, and
  once a menu of a bar is open, hovering another item of the bar opens that menu. Choosing an item fires `click` on it, toggles `aria-checked` (and fires `change` on the item,
  not bubbling, `new_value` the new state) and closes every open menu. A context menu is the same markup shown by script (`show_popover()` at a point).

```html res://ui/widgets.html
<!DOCTYPE html>
<html><head><style>
	.split { display: flex; width: 480px; height: 120px; }
	#left { box-sizing: border-box; background: #234; min-width: 80px; }
	#right { flex: 1; min-width: 0; background: #432; }
	[role=separator] { flex: none; width: 8px; background: #888; }
	[role=separator]:focus-visible { background: #fc0; }
	[role=tab][aria-selected=true] { border-bottom: 2px solid #fc0; }
	[role=menu] { background: #222; color: #eee; padding: 4px; }
	[role=menuitem]:focus-visible, [role=menuitemcheckbox]:focus-visible { background: #fc0; color: #000; }
	[aria-checked=true]::before { content: "\2713 "; }
</style></head><body>
	<div role="tablist" aria-label="Sections">
		<button role="tab" id="t-video" aria-selected="true" aria-controls="p-video">Video</button>
		<button role="tab" id="t-audio" aria-controls="p-audio">Audio</button>
	</div>
	<section role="tabpanel" id="p-video" aria-labelledby="t-video">Video settings</section>
	<section role="tabpanel" id="p-audio" aria-labelledby="t-audio" hidden>Audio settings</section>

	<div class="split">
		<div id="left"></div>
		<div role="separator" tabindex="0" aria-orientation="vertical" aria-valuenow="30" aria-valuemin="10" aria-valuemax="80" aria-label="Resize the list"></div>
		<div id="right"></div>
	</div>

	<div role="menubar" aria-label="Main">
		<button role="menuitem" popovertarget="file-menu" aria-haspopup="menu">File</button>
	</div>
	<div id="file-menu" role="menu" popover>
		<button role="menuitem">New</button>
		<button role="menuitemcheckbox" aria-checked="true">Show grid</button>
		<button role="menuitem" popovertarget="recent-menu" aria-haspopup="menu">Recent</button>
	</div>
	<div id="recent-menu" role="menu" popover><button role="menuitem">Level 1</button></div>
</body></html>
```

**A tree with columns: `<ui-tree>` (a UI kit component, task 635).** Control's `Tree` for a page: the ARIA treegrid pattern on a `bind:virtual` list, so a
tree of 100,000 nodes builds the rows in view only. It is `ui_kit/components/ui-tree.{html,gd}` (the kit registers it; outside the kit copy the two files, and
the `ui-tree` rules at the end of `kit.css`, and `HtmlView.register_component("ui-tree", html, gd)`). Give it a height (`ui-tree { height: 20rem }`).
- **Data.** `nodes` is an Array of Dictionaries `{"id": 1, "name": "Weapons", "weight": 4, "children": [...], "expanded": true, "checked": false}` and `columns` an Array
  of `{"key": "name", "title": "Name", "width": 240, "min_width": 40, "editable": true, "sortable": true, "resizable": true}`; a cell shows `str(node[key])`, the
  first column also carries the twisty, the indent and the check box, and a column with a title makes a header. Pass them with `bind:attr.nodes="items"
  bind:attr.columns="columns"` (the value itself arrives, not a copy) or set `tree.nodes = ...` on `el.get_component()`. `id` is the node's identity (keep them
  all one type: a node with none gets a negative int); `expanded` and `checked` (and an `id` it makes up, and a cell you edit) are written by the tree into your Dictionaries, and it announces each of those writes with `host.notify_bound_changed("nodes")`, so the other bindings of your page that read the same list update and the debug build's "changed without a notify_changed" check stays quiet: you do nothing. The data is never reordered.
  A change you make to the data yourself needs `refresh()`. Other attributes: `label` (the accessible name), `checkboxes`, `multiple`, `sortable="false"`, `resizable="false"`.
- **Keys** (the ARIA treegrid keys, row to row): Up, Down, Home, End, Page Up, and Page Down move; Right opens a closed node or steps into an open one; Left closes an open
  node or steps out to its parent; Enter activates; Space selects, or checks with `checkboxes`; F2 edits; `*` opens the siblings; letters jump to a node by its first
  column (the same letter again goes on to the next); with `multiple`, Shift+arrows extend, Ctrl+arrows move without selecting, Ctrl+Space toggles, Ctrl+A selects all.
  Up from the first row goes to the header (Left and Right, Enter or Space sorts, Ctrl+Left and Ctrl+Right resize, Down goes back). The D-pad is the arrows and accept
  selects a row, then activates it. The rows are one tab stop (the active row), and when a scroll has taken that row out of the window the scroll area is the stop instead and
  puts the focus back on it.
- **Mouse.** A click selects (Ctrl and Shift with `multiple`), the twisty opens, the box checks (a parent's box checks its subtree and shows all, some or none of its children), a double
  click on an editable cell edits it and on any other activates the node and opens it, a click on a header sorts (ascending, descending, none), the edge of a header cell is dragged to resize
  (a double click puts the width back; the last column takes what is left).
- **Editing** (`"editable": true`): Enter or leaving the field keeps the text, Escape drops it; a number column stays a number and text that is not one is not taken.
- **Reading it back.** Signals on `el.get_component()`: `selection_changed(ids)`, `activated(id)`, `toggled(id, expanded)`, `edited(id, key, old, new)`, `checked(id, state)`
  (0, 1, 2 for mixed), `sorted(key, ascending)`, `column_resized(key, width)`; the host also gets bubbling events of the same news with no data (`select`, `activate`,
  `toggle`, `edit`, `check`, `sort`, `resize`) for an `on:` handler, which reads the rest from the component. Methods: `refresh()`, `select(id, extend)`, `get_selected()`,
  `focus_node(id)`, `scroll_to_node(id)`, `expand(id)`, `collapse(id)`, `toggle(id)`, `expand_all()`, `collapse_all()`, `set_checked(id, on)`, `sort_by(key, ascending)`,
  `clear_sort()`, `begin_edit(id, key)`, `commit_edit()`, `cancel_edit()`, `get_node_data(id)`, `set_column_width(i, w)`.
- **Limits.** Rows are 32 px (`bind:virtual` takes a literal); no drag to reorder yet; the keyboard moves between rows, not between the cells of a row; the header's gap for the scroll bar is measured on a scroll and on a change of the nodes, not
  when the view is resized. Expanding, collapsing, and sorting walk the visible nodes again (about 1.5 ms per 1,000 of them).
- **What a screen reader gets.** `role="treegrid"` holding a header row and a `role="rowgroup"` of rows; each row has `aria-level` (1-based), `aria-posinset`, `aria-setsize`,
  `aria-expanded` (absent on a leaf), `aria-selected`, and its real `aria-rowindex`; the grid has `aria-rowcount` and `aria-colcount`; the check box is `role="checkbox"` with `aria-checked`
  `true`, `false`, or `mixed`; headers carry `aria-sort`. The engine reads these on any grid made of divs (`aria-rowcount`, `aria-colcount`, `aria-rowindex`, `aria-colindex`,
  `aria-level`, `aria-posinset`, `aria-setsize`), so a tree of your own built on `bind:virtual` says the same with the attributes bound.

**Scripted animation.** Times are milliseconds; `await` the signal.
`await el.animate([{"opacity": 0}, {"opacity": 1}], {"duration": 200, "fill": "forwards"}).finished`, or
`create_tween().tween_property(el, "css:opacity", 0.0, 0.2)` (seconds, as any Tween).

**Drag and drop.** The HTML API with Variant payloads. A target accepts only by calling `prevent_default()` in `dragover`.

```gdscript res://ui/drag_demo.gd
extends HtmlView

var dropped: Variant


func _init() -> void:
	load_html_string("""<!DOCTYPE html><style>.b { width: 90px; height: 90px } .b:-godot-drop-target { outline: 2px solid lime }</style>
		<div id="from" class="b" draggable="true" on:dragstart="start">item</div>
		<div id="to" class="b" on:dragover="over" on:drop="drop">slot</div>""")


func start(event: HtmlEvent) -> void:
	event.data_transfer.set_data("item", {"id": 7})


func over(event: HtmlEvent) -> void:
	if event.data_transfer.has_data("item"):
		event.prevent_default()


func drop(event: HtmlEvent) -> void:
	dropped = event.data_transfer.get_data("item")
```

To drop onto something in the 2D world, put a `DropZone2D` node there with a `shape`, set `accept_check` to
`func(data): return data is HtmlDataTransfer and data.has_data("item")` and connect `dropped(data, position)`. Its `highlight` node shows
by itself while something that fits is dragged. It follows the camera, works by gamepad and blocks no clicks: no Control needed.

How the picture feels, all off by default: `view.drag_glide = 150` (milliseconds) (glides back when refused, into the slot when taken), `view.drag_weight = 0.5`
(trails the pointer and leans), `view.drag_pull = 0.5` (leans to a slot that would take it). For one drag: `event.data_transfer.glide`, `weight`, `pull`.

**Settings menu.** Do not write volumes, full screen, or saving yourself: the `PlayerSettings` singleton applies, saves, and loads them. Bind
to the setting's name with `_` for `/`; nothing needs `notify_changed()`:

```html
<input type="range" min="0" max="1" step="0.01" bind:value="PlayerSettings.audio_music">
<input type="checkbox" bind:checked="PlayerSettings.video_fullscreen">
```

Ready-made: `audio/<bus>` (0 to 1, the bus name in snake_case), `video/window_mode`, `video/fullscreen`, `video/vsync`, `video/camera_shake` (0 to 1), `language`. The game's own:
`PlayerSettings.add("gameplay/shake", 1.0)` at start, then `PlayerSettings.get_value("gameplay/shake")`. Only what the player changed is saved.

**Flying things, effects, name tags.** One call each; never write a `_process()` for them:

```gdscript
coin.translate_to(counter, {"clone": true, "arc": 60}) # to an element of any view, a Control, a Node2D, a Node3D or a position
counter.play_effect("bounce") # also pop, shake, pulse, flash
counter.burst("sparkle") # also confetti, puff, coins, or a PackedScene of particles
tag.follow(player, {"offset": Vector2(0, -40)}) # position: absolute; left: 0; top: 0 in the CSS
```

All but `follow()` are on every `Node2D` and `Control` too. The first two return a handle: `await coin.translate_to(...).finished`. Times are in **milliseconds** (`{"duration": 500}`, or a string
such as `"0.5s"`), as in `animate()`, on a `Node2D` or `Control` too. `count`, `stagger`, `spread`, and `on_land` send several. `follow()` sets `data-follow="shown|edge|hidden"`
and `--follow-angle` for the CSS, and fires `followend` when the node (or a target element) goes. An element that leaves the page (`remove()`, `inner_html`, a row or part
`bind:for` or `bind:if` drops) stops following by itself: no `stop_following()` first, and putting it back does not start it again.

**Game feel outside the page.** Also one call each: `FloatingText.pop("+$5", element_or_node)`, `get_tree().transition_to_scene(path, {"effect": "circle"})`,
and `Spotlight.start([{"target": element, "text": "Drag this", "until": some_signal}], {"id": "first_day"})` (first-time help with the rest dark).

**Views made during play** (damage numbers, name tags, ghosts, pickups: a page made for a moment, driven by its model alone). A new view costs the load, the parse, and the first style and layout every time; `from_pool()` keeps the parsed page and gives back a view that **equals a new one** (same DOM, styles, layout, animations from their first frame, console, properties), for about a quarter less:

```gdscript
var tag := HtmlView.from_pool("res://ui/damage_number.html")  # a kept view of the page, or a new one
tag.model = {"amount": 12, "crit": true}
tag.size = Vector2(120, 40)
add_child(tag)
# when it has done its job (an animationend, a timer):
if not tag.release_to_pool():  # false: not idle, or the pool for this page is full. The view is untouched.
	tag.queue_free()
```

After `release_to_pool()` returns true the view belongs to the pool: do not touch or free it. A view is idle only when nothing but its model has changed it: `get_pool_refusal()` says why not, in words.
It refuses a view that was given input, whose page a script changed (`text_content`, `set_attribute`, `create_element`), that has a listener, a handle to an element, a style sheet, or an env() variable of its own, a focused or scrolled element, an open dialog, popover, drag or find,
a script animation or view transition, children, a script, groups, metadata, a signal connection, or an update in progress or over its budget. Pages with `<input>`, `<textarea>`, `<select>`, `<video>`, `<audio>`, `<canvas>`, `<iframe>`, `<godot-slot>` or a component, or with `bind:html`, `bind:value` or `bind:checked`, are never pooled
(`from_pool()` then returns an ordinary view). Drive the page by `model` and `notify_changed()` only. `HtmlView.clear_pool()` frees the kept views (call it when a level unloads); `get_pool_idle_count(path)` says how many wait.

**HUD over the game.** Leave `html` and `body` transparent: `mouse_passthrough_empty` lets clicks through wherever there is no element.
Containers that cover the screen need `pointer-events: none`, and their controls `pointer-events: auto`.

**View in a container.** `fit_content` (on by default) grows the view to its content. Turn it off for a full-screen page. A page that reads the view's size (`vh`, `vw`, `@media`) is measured at the size you give with `set_size()`, so the view
grows to what it needs at that size, not at 0 x 0. The minimum height is the content's height at the minimum width in a layout 0 px tall, so it costs a second
layout of the page after each layout, in a tree of the view's own: skipped (and the tree let go of) when the view is exactly as wide as its content needs
and no box in the page reads the height of the view (no percentage height or `min-height`, no positioned box, no table, no multicol), or its content
stops short of the view's bottom edge. A view that a container sizes to its minimum is the first case when its content's widths are whole pixels
(fixed widths): a HUD panel of fixed columns pays no second layout (and keeps no second box tree), one of text-sized columns pays it every frame.

**Pages you did not write** (mods): `sandbox = true` and `allowed_roots` set to the mod's folder, before loading. `sandbox` is off by default and stays off for the game's own pages. A sandboxed page:
- reads only inside its roots, with **no link that leaves them**: a symbolic link (or a Windows junction) in a root is followed to its real target, and a file, a folder, or a chain of links whose target is outside every root is refused like a path outside (one console line; a link to another file in a root, or in another allowed root, is fine, and so is a root that is itself a link; a link that cannot be resolved, dangling or looping, is refused). Every gate (images, fonts, style sheets and `@import`, sounds, video, frames, `-godot-*` urls, shaders, a file input's `set_files()`) asks the same `ResourceGate::allows_path()` (`allows_picked_path()` for a file system path from a dialog or a drop), so they cannot differ. Only a sandboxed page is checked, so the game's own pages read through their folders' links as before; hard links are not detectable. And only **plain files**, as bytes, never as Godot resources (a `.tres` can carry a script), of the types in `sandbox_file_types`: by default images `png jpg jpeg webp bmp svg`, fonts `ttf otf woff woff2`, sounds `wav ogg mp3`, video `ogv`, style sheets `css`, frames `html htm`. The game narrows or widens that list (`view.sandbox_file_types = PackedStringArray(["png", "css"])`, or add `"tga"`); a listed type is still only read as bytes and decoded, so listing `tres` makes nothing run. No `uid://`, no `.import`/`.remap`, no imported `.ctex`: a mod ships its source files, in `user://` or beside the game. `-godot-stylebox`, `-godot-material`, and `shader()` are off.
- cannot name an autoload or engine singleton (`OS`, `Input`, `Engine`, `PlayerSettings`) in a handler or binding, cannot use `%Name`, and may call only methods its own view, component, or model **script** defines (not `call()`, `set()`, `queue_free()`, `get_tree()`) and **whose name does not start with `_`** (`on:click="_on_buy"` and `{{ _total() }}` are refused: name it `buy`/`total`; the engine still calls `_ready()` and scripts still call their own private methods; in a sandboxed mod each try counts to the 20 refused operations; breaking), the methods of its own `HtmlEvent` and `HtmlElement`, and those of plain values (`name.to_upper()`). A method of any other object is refused, and so is a `Callable` or `Signal` argument. To let a mod do more, add a method to the model that does exactly that: `func buy(id): shop.buy(id)`, or list an autoload's method in `sandbox_allowed_calls` (empty by default): `view.sandbox_allowed_calls = PackedStringArray(["GameState.add_coins"])` lets `on:click="GameState.add_coins(5)"` run, and `"GameState"` lets the page call every method of that autoload or singleton. Prefer one method over a whole object, never list `OS`, `Engine` or `Input` for a mod, and know that a listed object can also be read by name. An object a listed method returns is not listed, a `Callable` or `Signal` argument is still refused, and `%Name` still reaches nothing. Both lists are also project settings (`html_ui/security/sandbox_file_types`, `html_ui/security/sandbox_allowed_calls`).
- cannot find or make objects with the global functions of an expression: `instance_from_id()`, `str_to_var()`, `bytes_to_var_with_objects()`, and `var_to_bytes_with_objects()` are refused (the call fails, the console says why), and so are `seed()` and `randomize()`, which change the random numbers the game draws. Maths, strings, `print`, `str()`, `typeof()`, `var_to_bytes()`/`bytes_to_var()` without objects, and the rest work as before. This closes the way to any live object by its instance id (the engine singletons have small, guessable ids) and to objects made from text (`Object(GDScript, "resource_path": ...)` could claim a resource path).
- cannot hand an engine object to its own elements: an `HtmlElement` or `HtmlEvent` method (`set_model()`, `call('set_model', x)`, `callv()`, `set('model', x)`) takes only elements, events, objects with a script (the game's own: the model, a component, an item of the model; also inside an Array or Dictionary argument), plain values, and the singletons the game lists in `sandbox_allowed_calls`. Otherwise `set_model(Engine)` followed by `bind:value="time_scale"` would write the engine's property. The game's own code is not filtered: `element.set_model(x)` from a script always works.
- does not load a resource from a component attribute: a `Resource`-typed `@export` of a component is not set from text (`<x-card data="res://card.tres">`, or a String given with `bind:attr.data`) in a sandboxed view, because the load would skip `allowed_roots` and the file kinds, and a `.tres` can carry a script that runs on load. The console says so at the attribute and the variable keeps its default. The game hands the object over with `bind:attr.data="card"` from its model, or sets it in the component's script. Not sandboxed, the path loads as before.
- gets one console entry for each blocked call or file, naming it and why; the page carries on without it.

**Mods that ship scripts** (`HtmlMods`, `HtmlMod`; `webgpu_notes/work/798_design.md`). A mod is a folder in `user://mods` (the project setting `html_ui/mods/folder`) with a `mod.json`: `id`, `name`, `version`, `api` (1), `scripts` (what it *asks* for: `"none"` default, `"sandboxed"`, `"full"`), `pages`, `sheets`, `components`. A page or component is a file name or `{ "html": ..., "script": "x.gd" }` (`.gd` or `.gdb`); every path stays inside the folder or is left out with a message. The mod never decides what its scripts may do, **the game does**, in code or in `html_ui/mods/default_script_policy`:

```gdscript
HtmlMods.set_default_script_policy(HtmlMods.SCRIPTS_NONE)               # the default
HtmlMods.set_source_script_policy("res://official_mods", HtmlMods.SCRIPTS_FULL) # every mod under a folder
HtmlMods.set_mod_script_policy("dark-shop", HtmlMods.SCRIPTS_FULL)              # one id; wins over its source
var mod := HtmlMods.load_mod("user://mods/dark-shop")                    # registers its components (tag id-name)
mod.load_page(view, "shop")                                              # sandboxed view of the folder; page script = model
```

- `SCRIPTS_NONE`: no script is loaded, not even compiled (a `static var` initialiser runs at compile time); pages, sheets, assets, and template-only components work. `SCRIPTS_FULL`: scripts run as the game's own code with engine access (`OS`, files, the tree): only for mods you wrote or reviewed. `SCRIPTS_SANDBOXED`: GDScript safe mode with limits (below); a mod that asks for `"sandboxed"` runs confined even under a FULL policy.
- A mod's pages are always sandboxed views (`load_page` sets `sandbox`, `allowed_roots` = the mod's folder). A FULL script is not a FULL page: `{{ OS.get_name() }}` in the page stays refused, but the page may call the methods its own page and component scripts define.
- A mod asking for more than the policy gives, or shipping scripts with `"scripts": "none"`, gets no scripts, with a line in `mod.get_messages()` and in the view's console. `HtmlMods.scan()` reads manifests only (safe on freshly installed mods).
- Components are registered as `id-name`, so a mod cannot shadow a game tag; a view made by `load_page` expands its own mod's components and the game's, not another mod's. A tag the game already has is not taken.
- **A mod without the FULL policy is confined, scripts or none** (NONE, SANDBOXED, or a manifest asking `"sandboxed"`). Its components are shown only in a view with `sandbox` on (elsewhere the element stays empty, with a console line). Outside the mod's own page (a view `load_page` made), everything its templates, and its sandboxed scripts' `inner_html`, write is **inert**: no `bind:`, `{{ }}` (left as text), `on:` or `link_clicked`, and its `for`, `popovertarget`, and submit buttons act only on the mod's own elements. A script listens with `add_event_listener()` and writes text with `text_content`; it may not set `on:`, `bind:`, `for`, `form`, `popovertarget`, or `href` on the game's elements. Pass data in with `<slot>` content (the page's own, so it binds and calls as usual) or attributes. A confined mod's page calls its own model and the view's script, not the script of the scene the view is in.
  - **Game components**: a confined mod's markup places only its own; `mod.grant_component("game-button")` (before its page or component is shown; `revoke_component`, `unload` take it back) lets it place one, which then does what you wrote with the attributes the mod chose. Without the grant the element stays empty. Markup the game's code or slot content writes needs no grant, and a mod script may not set attributes on an ungranted component nor `on:`/`bind:` inside a granted one.
  - **Events** from a confined mod's markup on a game page reach your handlers only when they are the player's input (click, pointer, mouse, touch, key, wheel, focus, gestures), with the mod's component element as `target`. `change`, `input`, `submit`, `close`, animation, and drag events stop there; the mod's own listeners on its component still get them. So pass choices to the game through a granted API.
  - **Forms**: a confined mod's controls are no part of your `<form>` (validity, submission, radio groups).
  - **Style sheets**: `mod.add_style_sheets(view)` puts the mod's `sheets` into your view; a confined mod's need `sandbox` on (`ERR_UNAUTHORIZED` otherwise), and are dropped if you turn it off. A `<link>` or `@import` naming them is skipped in an unsandboxed view. **Never** read a mod's `.css` yourself and pass it to `add_stylesheet_string()`: the view takes that text as yours, and none of the checks apply. **A confined mod's sheets style only what the mod wrote inside its own components** (breaking: they used to style the whole view). The game's elements, the mod's `<select>` picker and `:root`/`body` are untouched; the component element takes only what its component sheet may set; their `@keyframes`/`@font-face` lose to yours; nothing is confined on the mod's own page (`load_page`). To let a mod theme your elements, give it a variable or class to fill, or use FULL. A FULL mod's sheets style the whole view and can restyle, cover, or hide anything in it.
  - **Queries**: `view.get_element_by_id()` / `query_selector()` / `query_selector_all()`, `css/#id/...` paths, and an element query from your own elements do not find a confined mod's markup, so a mod cannot take one of your ids or classes. To read a mod's element, query from its component element: `view.get_element_by_id("shop-card").query_selector("#price")`. Your own `for`, `popovertarget`, `aria-controls`, and `#fragment` never resolve to one either. `HtmlUITester` sees everything.
  - **Its own box**: on your page the component element gets `contain: layout style paint` (content clipped to it, `position: fixed` fixed to it, `z-index` kept inside; `display: inline` and `inline-table` become `inline-block`, `contents`, and `table` become `block`; your slot content is clipped with it). Set `display: block` on it if it should fill the line. Its component sheets apply inside it only, and on the component element only `width`/`height`, padding, border, background, font, flex/grid-container, and text properties (not `min-*`, `max-*`, `vertical-align`, `position`, `margin`, `z-index`, `transform`, `box-shadow`, `outline`, `filter`, `animation`, `transition`, `order`, `grid-area`): position it from your own CSS. **Cap its size** with `max-width` and `max-height` on the component element in your CSS: they limit the whole border box, the mod cannot set or beat them, and its padding and borders are cut to fit (percentage padding is dropped then). Give them in px or a viewport unit: `em` follows the component's own `font-size`, a `var()` can be set by the mod, and a percentage limits the size but not the mod's px padding. Without them it is as big as it asks, pushing its neighbours. **The picker** of a `<select>` it wrote is in the top layer, so its sheets and `style` attributes do not reach the picker or the options there (yours and the UA's do, and it inherits from where the component sits, not from the mod's control). **Your sheets theme what is inside the box**: a mod that uses your class names gets your rules. They register no `@property`, their `@layer` names are their own, and their `@keyframes`/`@font-face` lose to yours of the same name. Its markup opens no popover (a granted component of yours keeps its menus). Its scripts set no `id`, `name`, `class`, `style`, `set_style()`, or `animate()` on elements you wrote, the component element included (a class of yours could move it out of its box): style and class inner elements, or use a `data-*` attribute and `:host([data-open])`.
  - **`bind:attr.` into a sandboxed mod component** hands its script what a granted method would return: copies of arrays and dictionaries, `null` for your objects, `Callable`s, and `Signal`s.
- **A sandboxed mod script** is `.gd`/`.gdb` compiled in safe mode. A component extends `HtmlComponent` or `RefCounted`, a page script `RefCounted`. It gets value types, math, `print`, and only: `HtmlElement` attributes, classes, `text_content`, `inner_html`, styles, its **descendants** (`query_selector`, `get_children`, `append_child`), form values, focus, `add_event_listener`, `animate`, `play`/`pause`, `notify_changed`; `HtmlEvent` getters, `stop_propagation`, `prevent_default`; `host`. No `get_parent`/`closest`/siblings/`get_model`/`get_component`, no engine classes, singletons, `load`, or method values of utilities (`arr.map(absf)`: wrap in a lambda). Sandboxed components expand, and elements answer, **only in views with `sandbox` on**.
- **Giving a sandboxed mod an API**: `mod.grant("api", game_api)` (any object with a script; `mod.revoke("api")` takes it back, so does `unload()`). The mod declares `var api` (untyped) in the page or component script and calls `api.buy(id)`; markup cannot call `api` itself, only the script's methods. The mod gets a stand-in: the methods and signals the object's own script declares (none `_`-prefixed, no properties, no engine methods), arrays and dictionaries copied both ways, every other object, `Callable`, `Signal`, or `RID` from the game turned into `null` (grant an object under a second name to let it be returned), callbacks it passes in filtered. A method that awaits returns `null`: emit a signal. Keep the API narrow and check every argument as hostile. Inside the method you are the game again: markup it writes (`inner_html`, `on:`, `bind:`, game components) is trusted like any of yours, so **never put a mod's string into markup**; write it with `text_content`. A callback of the mod's that you call there still writes as the mod.
- **Limits** (settings `html_ui/mods/sandbox/*`): script file 128 KiB; 4,000,000 loop turns and calls in one call into a script; 8 ms a frame (30 strikes in 120 frames) and 100 ms in one frame; 64 MiB of variables; 50 printed lines a second; 20 refused operations; one String 4 Mi characters, one container 1 Mi elements (a call that would pass either, `repeat`, `lpad`, `format`, `resize`, `range`, `+`, `decompress` (16 MiB) and the like, ends the function). Passing one switches the mod's scripts off with one error: `mod.is_disabled()`, `mod.get_disabled_reason()`; `load_mod` again to retry. Each mod is timed on its own, also when another mod's call reaches it. A sandboxed function ends at its first error in every build, release exports included; integer `/ 0` is an error. Typed variables and parameters make sandboxed scripts run close to normal speed in the editor. Comparing, hashing, printing, or copying containers that hold each other many times over is cut short (4 Mi elements in one go). Only source loads (no `.gdc`); a script nested past 128 levels of brackets and blocks (or a tree of 512: one long `a + b + ...`), with over 256 inner classes, or whose constant and variable initialisers add up to a depth of 4096, does not compile. No `RID` (an object cannot be turned into one). It **stops** escapes and only **limits** denial of service: memory is an estimate, compile time is not timed.
- On a web export FULL is refused unless `html_ui/mods/allow_full_on_web` is on (a full script reaches `JavaScriptBridge.eval`). A mod folder holds no scenes or resources (they can carry scripts); `.talk` dialogue files in mods are not supported (their expressions run unfiltered).

**Player text.** Use `{{ }}`, `bind:text`, or `text_content`. Never join it into `inner_html` or `load_html_string()`.

**Dialogue templates.** The kit has six pages that play a `DialogueRunner` (a `.talk` file; `docs/agents/Dialogue-Agent-Guide.md`): the classic box, speech bubbles, a
visual novel, a choice wheel, subtitles, and a chat log (`ui_kit/screens/talk*.html`, with `talk_base.gd` under their scripts and `ui_kit/dialogue/` for their CSS, four themes, and
`CUSTOMISING.md`). Each is bound to the runner as the page's model, so the page needs no script to show a conversation: `view.model = runner`, with `advance()` and
`choose(index)` as the handlers. The looks are `--dlg-*` custom properties (one vocabulary for all six, falling back to the kit's `--ui-*` tokens); a theme is a sheet of
them on `:root` added to `view.stylesheets` (`dialogue_theme = "parchment"`), because a sheet the page links beats the view's, so `:root { --dlg-x }` in a linked sheet would
hide a theme. `view.stylesheets` returns a copy, so `view.stylesheets.append(sheet)` changes nothing: take the array, add to it, and assign it back (`var sheets := view.stylesheets; sheets.append(sheet); view.stylesheets = sheets`); and a template rebuilds the array when it enters the tree, when `dialogue_theme` is set and when the kit's style changes (`kit.style_changed`), so add your own sheet after those and again from that signal (`CUSTOMISING.md`). Patterns they use that fit other pages: a part with a model of its own (`element.model = {"entries": history}`, then `notify_list_changed("entries")`: the log
and the backlog); a list laid out from a table when the stylesheet has no `sin()` (the wheel: `data-n` on the list, `li:nth-of-type(k)` rules, since a `<template>` is a child
too); a log that follows the newest row unless the reader scrolled up (`get_scroll_offset()`, `set_scroll_offset()`, `get_scroll_size()`, `scroll_to()`); `follow()` for a bubble over a `Node2D` or
`Node3D`; a locked choice that stays focusable (`aria-disabled`, not `disabled`) so a pad and a screen reader can read why; the whole line in a `.dlg-sr` element for a
screen reader while the visible copy types itself out and is `aria-hidden`.

**Converting a Control scene.** An existing scene of Controls becomes a first page: right-click the `.tscn` in the FileSystem dock and choose "Convert to HTML UI...", or run `godot --headless --scene-to-html res://menu.tscn res://ui/menu` (add `--no-theme` to leave out the sheet with the looks), or call `HtmlSceneConverter.convert_scene("res://menu.tscn", "res://ui/menu")` from an `EditorScript` (it returns a Dictionary with `files`, `unsupported`, and `notes`). It writes `menu.html`, `menu.css`, `menu.gd` (a script stub that extends `HtmlView`, with one method per signal the scene connects) and `menu_theme.css` (the look of every control the scene uses, as classes: `<button class="Button">`, a type variation or a node's overrides `class="Button Danger"`), with `menu_assets/` beside them (fonts, icons, and the StyleBox resources the looks use). A converted page looks like the scene: each look is read from the theme the engine uses for that control (the node's overrides, the themes above it, the project's theme, Godot's default), as a complete rule set, so no browser style shows through; a flat StyleBox is CSS, any other is a `.tres` drawn with `-godot-stylebox`. Take it as a start, not as the final page:
- A Control outside a container is `position: absolute` with `calc()` of its anchors and offsets; containers become flex and grid (`HBoxContainer` and `VBoxContainer` flex with `gap`, an expanding child `flex: ratio 0 0`, `GridContainer` grid, `MarginContainer` padding on a one-cell grid, `CenterContainer` `place-items: center`). Every node has an `id` from its name, so `get_element_by_id("Start")` finds what `$Start` was.
- Mapped: `Label`, `Button`, `LinkButton`, `CheckBox`, `CheckButton`, `LineEdit`, `TextEdit`, `SpinBox`, `OptionButton`, `MenuButton`, `ColorPickerButton`, `HSlider`, `VSlider`, `ProgressBar`, `TextureRect`, `NinePatchRect`, `ColorRect`, `Panel`, `PanelContainer`, `ScrollContainer`, `TabContainer`, `TabBar`, `ItemList`, `FoldableContainer`, `HSplitContainer`, `VSplitContainer` (the divider and the split offset), separators, and `RichTextLabel` (BBCode to HTML). A `Tree` is its empty frame (a script makes its items), a `MenuButton` has no menu items and a `GraphEdit` is a labelled empty box, each with a line in `unsupported`. A node with no mapping (an `AspectRatioContainer`, anything that is not a Control) is an HTML comment, a box for its children where it is a Control, and a line in `unsupported`. Read that list: nothing is dropped without it.
- Signals become `on:` handlers (`pressed` to `click`, `toggled` to `change`, `text_changed` and `value_changed` to `input`) and the stub gets a method for each. The page is static: `{{ }}` and `bind:` are yours to add.
- A converted page is laid out within a few pixels of the scene at one window size (a test holds this for boxes, flex and grid), and drawn like it: `tests/scene_to_html_pictures/run.sh` puts three scenes (a menu, a settings screen, a HUD, each in the default and a custom theme) beside their pages on the GPU and holds the share of differing pixels (what is left is mostly the anti-aliasing of text, which can sit a pixel off). Edit the converted page's classes in `menu_theme.css`; every node with that look follows.

### From C# and GDExtension

The API is bound through ClassDB, so C# and GDExtension use the same classes and the same pages. Both are tested (`modules/html_ui/tests/csharp/run.sh` on a mono
editor, `modules/html_ui/tests/gdextension/run.sh` with godot-cpp built from this build's `--dump-extension-api`), so read this as what runs, not what should.

- **Works in C#:** `new HtmlView()`, `LoadHtmlString`, `GetElementById(..).TextContent`, `Click()`, `NotifyChanged`, `HtmlUITester`; a model that is a `GodotObject`/`RefCounted`
  (`partial`, in a file named after the class) or a `Godot.Collections.Dictionary`; `bind:for` over a `Godot.Collections.Array`; `[Signal]`s; a `partial class Shop : HtmlView`
  as its own handler target and `Model = this`; a component script `partial class UiBar : HtmlComponent` with `_Ready(HtmlElement host)`, registered with
  `HtmlView.RegisterComponentSource("ui-bar", html, GD.Load<Script>("res://UiBar.cs"))` (the `.cs` beside the `.html` is not found by itself: only `.gd` and `.gdb` are).
- **Names are the C# ones.** Write `{{ Gold }}`, `bind:for="item in Items"`, `on:click="Buy"`, `on:click="Select(item.id)"` and `NotifyChanged("Gold")`: properties need no `[Export]`.
  Only a handler name is also tried in PascalCase (`on:click="buy"` finds `Buy`); `{{ gold }}` and `notify_changed("gold")` do not find `Gold`.
- **Does not work in C#:** a plain C# object or a `List<T>` as the model or in one: they cannot be a `Variant`, so `Variant.From` throws. Use a `GodotObject`
  (or a `Godot.Collections.Dictionary`) and `Godot.Collections.Array`. A named receiver (`on:click="gm.load_scene()"`) needs the C# name of the method. A component
  script may stay registered when the game quits (the registry lets go of it when the module shuts down); `HtmlView.UnregisterComponent(tag)` is only for taking a tag away while running.
- **GDExtension (C++, godot-cpp):** `memnew(HtmlView)`, `load_html_string`, `set_model(Ref<YourModel>)`, and `notify_changed` work; a model's methods and properties are bound with
  `ClassDB::bind_method` and `ADD_PROPERTY` and used by their bound (snake_case) names; a handler may take `HtmlEvent`. A component's script must be a `Script` resource
  (GDScript or C#): a native extension class cannot be one, so put its logic in the model. Generate the bindings from your own build's `--dump-extension-api`,
  as the fork's classes are not in the stock one. The first `--import` of a project with a new extension aborts the editor once; run it twice.

## 8. Testing

```gdscript res://tests/test_shop.gd
extends SceneTree


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	root.size = Vector2i(1280, 720)
	var shop: HtmlView = load("res://ui/shop.gd").new()
	root.add_child(shop)
	shop.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var ui := HtmlUITester.create(shop)
	ui.settle()
	ui.assert_exists(".slot", 2)
	ui.assert_exists("#buy:disabled")
	ui.click(".slot")
	ui.assert_exists(".slot.selected", 1)
	ui.click("#buy")
	ui.assert_shown_text("#gold", "80 gold")
	ui.click("#buy")
	ui.assert_shown_text("#gold", "40 gold")
	ui.assert_exists(".slot", 1)
	var left := [false]
	shop.left_shop.connect(func() -> void: left[0] = true)
	ui.click("#leave")
	ui.assert_visible("#sure")
	ui.press_key(KEY_ESCAPE)  # a modal dialog closes itself
	ui.settle()
	ui.assert_visible("#sure", false)
	ui.click("#leave")
	ui.click("#yes")
	if not left[0]:
		printerr("left_shop was not emitted")
	quit(0 if ui.get_failure_count() == 0 and left[0] else 1)
```

- Every call returns true or false, records failures, and steps frames itself. `click()` fails if something covers the target, which is a find.
- The tester owns the clock: time moves by `step()`, `advance(msec)` (every time in the HTML UI is milliseconds, `wait_for`'s timeout too), `settle()`, `wait_for(condition, timeout)`.
- A selector that matches nothing prints an outline of the page. `get_outline()` is the cheapest way to see what is on it.
- `HtmlUITester.from_html(html, size, base_path)` tests a fragment with no scene. `compare_golden()` needs a window and project fonts.
- **Every page, every state, as pictures**: `HtmlUIGallery` (editor builds) turns a folder into cells (`scan(folder)`, `make_standard_cells()`; a cell is
  a page in a state, style sheet, theme variant, colour scheme and text scale, its id is its golden's path), draws them (`queue_cells()`, `cell_rendered`) and
  compares each with its golden (`compare_cell()`); `inspect_cell()` builds one with no window. A state is held on the page's `autofocus` element, else its first
  button, link, or input (`data-gallery-target` picks another). `modules/html_ui/tests/gallery/run.sh` runs it for the kit (`--pictures` draws, `--update-goldens`
  writes them; look at them first). A component with no `<tag>.sample.html` is a problem, not a page.
- A target is a selector, an `HtmlElement`, or `{"role": "button", "name": "Buy"}` (the accessibility tree's role and name: it survives a change of markup). A game with a stack of screens tests with `HtmlUITester.create_for_stack(stack)`: it drives whichever screen is on top, `wait_for_screen("res://ui/options.html")` waits for the next one, and `press_action("ui_cancel")` goes through the stack as a pad button does.

### Recording a session into a test

Play once, get the test. `HtmlUIRecorder` listens to the input that reaches a view or a stack and writes an `HtmlUITester` script that names elements by what a test would (`#id`, `[data-test="x"]`, role and name, tag and class, and only last their place in the page, marked `# fragile` and listed in `get_warnings()`), never by coordinates:

```gdscript
var rec := HtmlUIRecorder.create(shop)  # an HtmlView or an HtmlScreenStack
rec.start()
# ... play, or let a script drive the view ...
rec.stop()
rec.save("res://tests/recordings/shop_flow.gd")
# In a test (the script is `static func run(t: HtmlUITester) -> bool`; false means a step failed, t.get_failures() says which):
var ok: bool = load("res://tests/recordings/shop_flow.gd").run(HtmlUITester.create(shop))
```

- Steps: `click` (also `double_click`, button 2 and 3), `drag`, `scroll`, `type_text` (one step for a run of typed text), `press_key`, `press_action` (a pad of another player, see `set_player_device`, is written as `press_action(&"ui_accept", 0.0, 1)` and moves that player's focus when played). A click lands on the element's center when played back, so a slider is not clicked where the player chose.
- Waits come with it: `wait_for(target)` before a step aimed at something that was not on the page when the step before began (a dialog, a filled list), `wait_for("#go:not(:disabled)")` for something that was disabled then, and for a stack `wait_for_screen(...)` before a step on another screen and at the end. Give the elements an `id` or `data-test` first, or the script is built from fragile paths.
- A screen of a stack is recorded with its stack, and the script plays with `create_for_stack`. In the editor the HTML UI tab of the debugger has a Record button for the running game: stop writes `res://tests/recordings/<view>_<date>_<time>.gd` and opens it (`<view>` is the view's node name, or its page's file name when the view is named `@HtmlView@2` because a script made it). `tests/record_harness/run.sh` drives the button end to end in a windowed editor.
- Check the written script into the repository and run it in CI: when the page changes so a step cannot find its element, `run()` returns false with the selector in `get_failures()`. Not in an export template built with `html_ui_tester=no`.

### The model history

To find which change made a binding run, or to look at the page as it was after an earlier change, turn the model history on with `view.set_model_history(true)`. Each `notify_changed()`, `notify_list_changed()`, and `changed` or `property_changed(name)` of the model is then an entry in `view.get_model_history()`: its `kind` and `detail` (the path or name), `changes` (the members of the model that differ, `before` and `after` as text) and `bindings` (what it ran: `kind`, `element`, `expression`, `where` as `file:line`, `before`, `after`, `wrote`). `model_history_step(-1)` and `model_history_step(1)` put the model in the state of the entry before or after and the page shows it; `model_history_step_to(seq)` goes to one (`0` is the start); the writes of a step are not entries. DevTools has the same in the `ModelHistory` domain (`enable`, `getEntries`, `stepBack`, `stepForward`, `stepTo`, `clear`, `disable`). Off by default; members are the script variables not starting with `_` (or the keys of a Dictionary model), an `Array` or `Dictionary` member is copied, an `Object` member is the same object, and a model set on an element of its own is not followed.

## 9. API index

Signatures and details: `modules/html_ui/doc_classes/<Class>.xml`. `get_x()` and `set_x()` pairs are properties too. JavaScript spellings do not
exist: no `innerText`, `classList` or `style.x`, but `text_content`, `add_class()`, and `css.x`.
`el.get_view()` is the `HtmlView` that shows an element (null once the element is gone or its view freed; a sandboxed mod script
cannot call it), and `el.get_bounding_rect()` is in that view's coordinates.

<!-- check:api -->
- `HtmlView` content: `document` `stylesheets` `load_html_string` `add_stylesheet_string` `clear_stylesheet_strings` `register_component` `register_component_source` `rescan_components` `register_property` `set_env_variable`
- `HtmlView` elements: `get_element_by_id` `query_selector` `query_selector_all` `create_element` `get_body` `get_document_element` `get_focused_element` `get_element_at_point` `scroll_to` `scroll_to_fragment` `find_text`
- `HtmlView` data: `model` `notify_changed` `bind_preview` `bind_poll` `get_binding_stats` `set_model_history` `get_model_history` `get_model_history_state` `model_history_step` `model_history_step_to` `clear_model_history`
- `HtmlView` debugging: `update_now` `get_css_warnings` `get_update_stats` `get_paint_stats` `find_text_overflows` `audit_accessibility` `get_accessibility_tree_text` `set_debug_draw` `highlight_element` `set_forced_state` `is_update_suspended`
- `HtmlView` input and feel: `route_action` `focus_next_element` `move_focus` `set_player_device` `get_player_device` `get_device_player` `get_players` `clear_players` `set_player_focus` `virtual_cursor_enabled` `play_ui_sound` `haptic` `announce` `start_view_transition` `html_event` `from_pool` `release_to_pool` `get_pool_refusal` `link_clicked` `painted`
- The `HtmlUI` singleton (not tied to a view): `format_number` `format_currency` `format_date` `format_percent` `format_relative_time` `set_fallback_fonts` `set_emoji_font` `set_system_fonts_enabled` `set_hyphenation_dictionary` `ensure_input_actions` `get_input_device` `set_input_device` `input_device_changed`
- `HtmlView` options: `fit_content` `mouse_passthrough_empty` `mouse_text_selection` `touch_text_selection` `text_scale` `theme_variant` `color_scheme` `reduced_motion` `text_rendering` `title_tooltips` `tooltip_delay` `popups_leave_view` `sandbox` `allowed_roots` `sandbox_file_types` `sandbox_allowed_calls` `update_budget_ms` `inert`
- `HtmlElement` content: `text_content` `inner_html` `insert_adjacent_html` `value` `checked` `get_attribute` `set_attribute` `remove_attribute` `has_attribute` `add_class` `remove_class` `toggle_class` `has_class` `set_style` `get_style` `css` `set_shader_parameter`
- `HtmlElement` tree: `query_selector` `query_selector_all` `closest` `matches` `get_parent` `get_children` `append_child` `insert_before` `remove` `is_valid` `is_same` `get_component` `get_binding_variable` `model` `notify_changed`
- `HtmlElement` geometry and motion: `get_bounding_rect` `get_transformed_bounding_rect` `get_computed_style` `animate` `get_animations` `scroll_into_view` `scroll_to` `scroll_to_index` `get_virtual_range` `get_virtual_row` `typewriter_skip` `typewriter_advance`
- `HtmlElement` behaviour: `focus` `blur` `click` `add_event_listener` `remove_event_listener` `dispatch_event` `on_draw` `queue_redraw` `get_computed_style` `get_computed_styles` `get_matched_declarations` `get_scroll_offset` `set_scroll_offset` `play_ui_sound_for` `show` `show_modal` `close` `is_open` `return_value` `show_popover` `hide_popover` `toggle_popover` `request_submit` `check_validity` `set_custom_validity` `set_pointer_capture` `play` `pause` `set_canvas_texture` `set_canvas_viewport`
- `HtmlEvent`: `type` `target` `current_target` `related_target` `position` `button` `key` `code` `keycode` `shift_key` `ctrl_key` `delta` `data_transfer` `action` `progress` `direction` `prevent_default` `stop_propagation` `create`
- `HtmlAnimation`: `finished` `play` `pause` `reverse` `finish` `cancel` `commit_styles` `playback_rate` `play_state`
- `HtmlScreenStack`: `push` `pop` `replace` `back` `clear` `get_top` `get_depth` `stylesheets` `transition_timeout` `allow_pop_root` `screen_pushed` `screen_popped` `screen_removed` `back_requested`
- `HtmlUIRecorder`: `create` `start` `stop` `save` `get_steps` `get_warnings` `get_gdscript` `steps_to_script` `step_recorded`
- `HtmlUITester`: `create` `create_for_stack` `from_html` `click` `hover` `focus` `type_text` `press_key` `press_action` `drag` `scroll` `step` `advance` `settle` `wait_for` `wait_until_gone` `wait_for_text` `wait_for_screen` `assert_screen` `assert_exists` `assert_missing` `assert_text` `assert_shown_text` `assert_visible` `assert_style` `assert_attribute` `assert_value` `assert_focused` `assert_rect` `get_outline` `get_failures` `get_last_error` `capture` `compare_golden`
- `HtmlUIGallery` (editor builds): `scan` `make_cells` `make_standard_cells` `apply_cell` `inspect_cell` `queue_cells` `compare_cell` `get_golden_path` `get_entries`
- `HtmlView3D`: `document` `size` `resolution` `shape` `redraw_mode` `get_view` `request_redraw` `mouse_input`
- `HtmlSceneConverter`: `convert_scene` `bbcode_to_html`
- `HtmlDataTransfer`: `set_data` `get_data` `has_data` `types` `effect_allowed` `drop_effect`
- `HtmlModel`: `notify_changed` `property_changed`

`element.remove()` detaches: the handle stays valid and can be appended again; the element is destroyed when its last handle goes. A component in it runs `_removed` on removal and `_ready` again when put back. Names from before 1.0 (`content_minimum_size`, `queue_draw`, `get_scroll_position`, the view's `get_computed_style(el, ...)` and the like) still work until 2.0 and print a deprecation warning once: never write them. So do the `String` device and family of `HtmlInputGlyphs.describe_action()` and `describe_bindings()`: pass `HtmlUI.get_input_device()` and `get_gamepad_family()`, or the `HtmlUI.INPUT_DEVICE_*` and `GAMEPAD_FAMILY_*` values. **Every time in script and in the `html_ui/*` project settings is milliseconds.**

Project settings are under `html_ui/*` (defaults in `register_types.cpp`). Examples: `modules/html_ui/examples/` (`data_binding`, `inventory_rows`,
`context_menu`, `drag_drop`, `jam_ui`, `pause_menu` with tests, `style_variables`, `theme_stylesheet`, `theme_variants`); `examples/README.md` says what each shows, and every
page of them and of the kit passes `--html-check` at 1280x720 and 390x844.

## 10. Traps

| Symptom | Cause |
| --- | --- |
| A style has no effect | It was dropped: `get_css_warnings()`. Not listed? Another rule wins: `get_matched_declarations()` |
| Data changed, page did not | No `notify_changed()`, or the wrong path (a debug build warns with the path; an `@observable` `HtmlModel` needs none), or an Array or Dictionary changed in place on an `@observable` model without `notify_property(&"name")` |
| Typed text or focus lost when a list updates | `bind:for` without `bind:key` |
| `on_draw` draws nothing, or the old picture | The callback draws from the context `d` it is given (a kept one refuses to draw), and `queue_draw()` was not called after the state changed. A view with an `on_draw` is not taken back by the pool |
| A component shows but does nothing | Its script failed to load (often a second `var host`); see the warning |
| A component has no size | Custom tags are `display: inline`: set `:host { display: block }` |
| An `<a href="https://...">` does nothing | The engine follows no link but a `#fragment`: connect `view.link_clicked(href, element)` and decide (`OS.shell_open()` after checking the address) |
| `set_style()` changes nothing | A warning names why (a property that is not CSS, a length with no unit); `get_css_warnings()` lists it with `"source": "script"` |
| An element is null | `bind:if` took it out, or the page has not loaded. Check `is_valid()` on a handle kept over an `await` |
| Percent height does nothing | The parent has no definite height: `html, body { height: 100% }` |
| Pad A and B work in the page but not in your own code | Godot's `ui_accept` and `ui_cancel` have no pad button by default; the page handles A and B itself. Add them to the InputMap |
| A rounded clip turns square | It is inside a `filter`, material, or `mask`; canvas groups do not nest |
| Text missing on the web | Web exports have no system fonts: ship one with `@font-face` |
| Text blurry when scaled | `-godot-text-rendering: msdf` |
| Big text is a staircase in a pixel art project | The project default filter is Nearest and MSDF glyphs follow it: set `texture_filter = TEXTURE_FILTER_LINEAR` on the view |
| A bar or number is always 0 | Integer division in the binding |
| A popup is cut off at the edge of a small view | `popups_leave_view` is off, or it is a `dialog` or a popover with no anchor (`-godot-layer: viewport`), or a `Control` above the view clips |
| `:first-child`, `:nth-child()`, or `li:first-child` is one off on a `bind:for` list | The `<template>` stays in its parent as the first child. Use `:nth-of-type()` / `:first-of-type`, or stripe with `bind:class.odd="index % 2 == 1"` |
| `--html-check` says a page has contrast and target errors that the game does not | The page links no style sheet (the game sets `stylesheets` from script). Link the sheets in the page |

### On stock Godot (the GDExtension)

`godot-htmlui-gdextension` builds this module for stock Godot 4.8. Pages are written the same way. Where stock's renderer differs:

- A back buffer copy has alpha 1 everywhere. So a `mix-blend-mode` or `backdrop-filter` inside an isolated or transparent context (one
  drawn into a viewport of its own: `isolation`, a blend or 3D context, or a view with `-godot-material`) reads a second viewport that
  draws the context up to it: the pictures match, at the cost of one more viewport and a second draw of what is behind, for each such
  element. Inside an `opacity` group or a rounded clip within that context it still reads black where nothing is drawn.
- A backdrop or blend copies the whole render target, not the element's rectangle.
- On Compatibility (the web export) stock gives an opaque viewport 2 bits of alpha in its back buffer, which bands every blur. So
  the extension makes the viewport of an `HtmlView` transparent (`get_viewport().transparent_bg` reads `true`) and draws the
  project's clear colour back as a canvas below every layer. It looks the same. It does not do this for a viewport with an active
  `Camera3D` (a transparent viewport draws no sky), a `SubViewport` that does not clear every frame, or a clear colour with
  alpha: there blurs still band. Turn it off with `html_ui/rendering/transparent_viewport_in_compatibility`.
- On Compatibility a blur in a target under 1024 px wide can show a faint grid at large radii (stock makes fewer mip levels than
  the fork for small targets).
- Text is placed with advances rounded to 1/64 px a glyph (the fork's exact advances are not in stock), so an exact-fit line or a
  button can be 1 px narrower and glyphs sit up to a fraction of a pixel apart.
- On Linux, stock picks a different system font than the fork for a character no font of the page has (a fontconfig query bug
  stock has and the fork fixed). The extension has no built-in non-Latin fallback faces, as an exported game of the fork has none;
  name a font in `html_ui/text/fallback_fonts_by_language` where it matters.
- A view with nothing to do stays on the process list (no `html_ui/performance/idle_views_sleep` setting): with many views on
  screen, each costs a little every frame.
- CSS shaders (`shader()`, `url(*.gdshader)`, `-godot-material`, `-godot-effect`) work. A shader that does not compile is reported by
  the engine's own error, not by the view, and one with an `#include` is redrawn every frame as if it used `TIME` (all renderers).

## 11. Keeping this file true

Any change to `modules/html_ui` that a page or script author could notice (an API, attribute, CSS property or value, a default, an input or
focus rule, a performance rule, a trap) updates this file in the same commit, next to the class docs and the wiki. The wiki's class
pages (`HTML-CSS-UI-Class-*.md`) are generated from `doc_classes/*.xml`: after a class XML change run
`python3 modules/html_ui/docs/make_wiki_class_ref.py` (writes into `../godotwebgpu.wiki`) and commit the wiki, never edit those pages by
hand, and `make_wiki_class_ref.py --check` exits 1 when the wiki's pages are not what the XML gives. Then run
`modules/html_ui/tests/agent_guide/run.sh` (headless, seconds). It fails when a snippet breaks, a name is gone, a "works" item stops
working, or a "does not" item starts to. Prefer replacing a line to adding one: this guide is read whole, so it stays short.
