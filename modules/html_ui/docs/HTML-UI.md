> **Coding agent?** Work from `HTML-UI-Agent-Guide.md` in this folder: its code, its CSS lists and its API names are run against the engine by `tests/agent_guide/run.sh`. This page covers the same ground for people and is checked by hand; where they disagree, the guide wins.

Build game UI in HTML and CSS, drawn and driven by the engine, with no browser inside it.

`html_ui` is a module of this fork. An `HtmlView` node loads an `.html` file and its `.css` files, runs the style
cascade and layout (block, inline, flex, grid, multi-column, floats, tables, positioning) itself, and paints the result as
ordinary canvas items. Mouse, touch, keyboard and gamepad input go through a DOM-style event system, and GDScript talks to
the page through a small set of classes. There is no JavaScript and no web engine: the page is a layout and styling language for your UI, and
your game logic stays in GDScript.

## Why

- Menus, HUDs, inventories and settings screens are mostly boxes in rows and columns. Flex and grid describe that in a
  few lines, where Control containers need a node per box.
- Hover, press and focus styles, transitions and animations are CSS rules, not code.
- Text wraps, scrolls and resizes the way you expect, and one stylesheet can restyle every screen.
- You can write the layout in a text editor, save, and see it change in the running game (hot reload).

## What you get

| Piece | What it is |
| --- | --- |
| `HtmlView` | A `Control`. Its `document` property is the page to show. It fills its own rectangle, so anchor it like any Control |
| `HtmlDocument` | The `.html` resource. Loads and saves as text |
| `CssStyleSheet` | The `.css` resource. Loads and saves as text |
| `HtmlElement` | A handle to one element, for GDScript: classes, attributes, styles, text, children, listeners |
| `HtmlEvent` | The event object your handlers receive |
| `<godot-slot name="...">` | A box in the page where a normal Godot Control is placed. See [Scripting](HTML-UI-Scripting#godot-slot) |

## Quick start

1. Make a folder in your project and save this as `hello.html`:

   ```html
   <!DOCTYPE html>
   <html>
   <head>
   	<style>
   		body { font-family: sans-serif; display: grid; place-items: center; height: 100%; margin: 0; }
   		button { font-size: 1.25rem; padding: 0.75rem 1.5rem; }
   	</style>
   </head>
   <body>
   	<div>
   		<button on:click="_on_hello">Say hello</button>
   		<p id="out"></p>
   	</div>
   </body>
   </html>
   ```

2. Add an `HtmlView` node to a scene, anchor it to the full rect, and drag `hello.html` into its `document` property.
3. Attach a script to the `HtmlView`:

   ```gdscript
   extends HtmlView

   func _on_hello(event: HtmlEvent) -> void:
   	get_element_by_id("out").text_content = "Hello from HTML"
   ```

Run the scene and click the button. The `on:click="_on_hello"` attribute calls `_on_hello` on the script of the `HtmlView`,
or, if that script has no such method, on the owner of the scene. The method may take the event, as above, or no
arguments at all. The attribute can also be a call with arguments, `on:click="select(item.id)"`, and the event is passed
last if the method has a parameter left for it ([Scripting](HTML-UI-Scripting#handling-events)).

## How a screen is put together

The pattern that works best in a game is one scene per screen, with the `HtmlView` as the scene's root:

```
menu.tscn        HtmlView with menu.gd and document = menu.html
menu.html        the structure
menu.css         the look, linked from the page with <link rel="stylesheet" href="menu.css">
menu.gd          the handlers: what a click does
```

The page says what is on screen and the script says what happens. Keep game state in the script (or an autoload) and
write it into the page when it changes; do not read game state back out of the page. The `jam_ui` example project in
`modules/html_ui/examples/jam_ui/` is built like this: a main menu, a HUD over a 3D scene, an inventory grid, an options
panel and a scrolling leaderboard, with one `main.tscn` that swaps them.

### Linking CSS and fonts

`<link rel="stylesheet" href="...">` loads a `CssStyleSheet`; a relative `href` is resolved against the page's own path,
and so are the `url(...)` values inside a stylesheet against that stylesheet. `<style>` blocks work too. You can also
fill the view's `stylesheets` array in the inspector, or call `add_stylesheet_string()` from script.

Generic font families (`sans-serif`, `serif`, `monospace`, `system-ui`) use the engine's system fonts. To ship your own
font, declare it with `@font-face` and a path to a font file in the project:

```css
@font-face {
	font-family: "Inter";
	src: url(../fonts/Inter_Regular.woff2);
	font-weight: 400;
}
```

### Sizing and input

- The page's viewport is the size of the `HtmlView`. `html, body { height: 100%; }` makes the body fill the view.
- One CSS pixel is one pixel of the Control. With the project's stretch mode set to `canvas_items`, the whole UI scales
  with the window like any other 2D UI.
- The `background` of `html` and `body` is transparent unless you set one, so a HUD can sit over a 3D scene.
- A view takes all mouse input inside its rectangle, except over nothing but a transparent root or body, which lets the
  mouse through to what is under the view while `mouse_passthrough_empty` is on (the default). For a view that must never
  block the game behind it, set `mouse_filter` to `Ignore`.
- A button, a link with an `href`, an input, or any element with a `tabindex` takes keyboard focus. Tab moves focus,
  Enter and Space activate it, and the `ui_*` actions move it on a gamepad (see
  [CSS Support](HTML-UI-CSS-Support#godot-extensions)).

### Hot reload

`HtmlDocument` and `CssStyleSheet` emit `changed` when their file is reloaded, and a view using them applies the new
version at once. Edit the CSS in your editor, switch to the running game (or reimport in the editor) and the screen
restyles without a restart. Script changes still need a restart, as for any scene.

## Limits worth knowing before a jam

- There is no JavaScript. `<script>` elements do nothing, and `javascript:` links do nothing.
- A short list of CSS is not supported (`zoom`, `will-change`, `shape-outside`, `@container style()` and a few others);
  filters, 3D transforms, `:has()`, masks, multi-column layout and the rest of the modern list work. The full list is in
  [CSS Support](HTML-UI-CSS-Support#not-supported), so check it before you design around one.
- Layout is not free. A screen with a few hundred elements is fine. A list of thousands of rows is not; page it, or only
  create the rows that are visible.

## Pages

| Page | Contents |
| --- | --- |
| [Agent Guide](HTML-UI-Agent-Guide) | One file with the rules, a complete example, the dialect, what CSS does not work, costs and traps. Run against the engine by a test |
| [Manual](https://github.com/Shane-Gadsby/godotwebgpu/wiki/HTML-CSS-UI-Manual) (wiki) | Step by step tutorials for building menus, HUDs, settings screens and more |
| [Scripting](HTML-UI-Scripting) | `HtmlView`, `HtmlElement` and `HtmlEvent`, `on:<event>` attributes, listeners, capture and bubble |
| [CSS Support](HTML-UI-CSS-Support) | Selectors, properties, units and at-rules that work, what does not yet, and the Godot extensions |
| [Jam Cheatsheet](HTML-UI-Jam-Cheatsheet) | Ten snippets for the things a game UI needs most |

## See also

- [HTML UI Scripting](HTML-UI-Scripting)
- [HTML UI CSS Support](HTML-UI-CSS-Support)
- [HTML UI Jam Cheatsheet](HTML-UI-Jam-Cheatsheet)
- [CSS reference](https://developer.mozilla.org/en-US/docs/Web/CSS) (MDN). Most of it applies as written; the support
  page says where it does not.
