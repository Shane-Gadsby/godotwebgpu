> **Coding agent?** Work from `HTML-UI-Agent-Guide.md` in this folder instead: it is checked against the engine, and parts of this page are older.

What HTML and CSS an `HtmlView` understands, what it does not yet, and the extensions made for games.

The rule is: where something is supported it follows the CSS specification and Chrome's behaviour, and layout is checked
against Chrome by a test harness. Where it is not supported, the declaration is ignored (the rest of the rule still
applies), as in any browser. A rule, a selector or a value that fails to parse is skipped without stopping the rest of the
stylesheet.

This page covers the first release. The list at the end says what is missing.

## HTML elements

Pages are parsed with a real HTML parser, so the usual shorthand works (omitted `<html>`, `<head>` and `<body>`, unquoted
attributes, void elements). Anything you would write in a UI works: `div`, `span`, `p`, `h1` to `h6`, `ul`, `ol`, `li`,
`a`, `button`, `img`, `input`, `textarea`, `select`, `label`, `header`, `nav`, `main`, `section`, `footer`, `strong`, `em`,
`kbd`, `br`, `hr`, and so on. Unknown tags are treated as inline elements.

`<img src="res://icons/sword.png">` and CSS `url()` values load images from the project. Relative paths resolve against
the file that names them.

### Presentational attributes

The old HTML attributes that style a page still work, mapped to CSS the way the HTML Rendering section and Chrome map them.
They count as author rules of specificity zero that come before every other author rule, so any rule in a stylesheet, any
`style=""` and any `set_style()` call overrides them, and a script that changes the attribute restyles the element.

| Element | Attributes |
| --- | --- |
| `body` | `bgcolor`, `background`, `text`, `link` (the colour of `a` elements with an `href`; `vlink` and `alink` are not read) |
| `table` | `bgcolor`, `background`, `border`, `cellspacing`, `cellpadding`, `rules`, `width`, `height`, `align` |
| `thead`, `tbody`, `tfoot`, `tr` | `bgcolor`, `background`, `align`, `valign`, `height` |
| `td`, `th` | `bgcolor`, `background`, `align`, `valign`, `width`, `height` (a zero is ignored), `nowrap`; the table's `border`, `cellpadding` and `rules` give the cells their border and padding |
| `col`, `colgroup` | `width` |
| `caption` | `align` (`top`, `bottom`) |
| `div`, `p`, `h1` to `h6` | `align` |
| `img` | `width`, `height` (also the aspect ratio), `border`, `hspace`, `vspace`, `align` |
| `hr` | `width`, `size`, `align`, `color`, `noshade` |
| `font` | `color`, `size` (1 to 7, `+n`, `-n`), `face` |
| `ol`, `ul`, `li` | `type` |

Colours follow the legacy colour parser of the HTML standard (`bgcolor="ff8800"`, `"#f80"`, `"chucknorris"`). Lengths take
pixels or a percentage (`width="50%"`). `align="center"` on a `div`, `p` or `<center>` also centres a block child with a
fixed width, such as a table, which Chrome does through `text-align: -webkit-center`. The table `frame` attribute, `bordercolor`,
`vlink`, `alink`, the body margin attributes, and `start`/`value` on lists (counters have their own page) are not read.
`align="middle"` on an `img` is `vertical-align: middle`, which Chrome places about a pixel differently.

## Selectors

| Kind | Supported |
| --- | --- |
| Basic | `*`, `div`, `.class`, `#id`, and compounds of them: `button.primary#play` |
| Attribute | `[a]`, `[a=v]`, `[a~=v]`, `[a\|=v]`, `[a^=v]`, `[a$=v]`, `[a*=v]`, with an optional `i` flag |
| Combinators | descendant (space), child `>`, next sibling `+`, later sibling `~` |
| Structure | `:root`, `:empty`, `:first-child`, `:last-child`, `:only-child`, `:first-of-type`, `:last-of-type`, `:only-of-type`, `:nth-child()`, `:nth-last-child()`, `:nth-of-type()`, `:nth-last-of-type()` (`2n+1`, `odd`, `even`, and `of <selector>`) |
| Logic | `:not()`, `:is()`, `:where()` |
| State | `:hover`, `:active`, `:focus`, `:focus-visible`, `:focus-within`, `:checked`, `:disabled`, `:enabled`, `:target`, `:link`, `:any-link`, `:placeholder-shown` |
| Language | `:lang()`, `:dir()` |
| Pseudo-elements | `::before`, `::after`, `::placeholder`, `::selection`, `::marker` |
| Nesting | CSS nesting with `&`: `.btn { &:hover { ... } }` |
| Godot | `:-godot-gamepad` |

`:focus-visible` matches focus that came from the keyboard or a gamepad, and not a mouse click on a button, which is what
you want for focus rings. `:hover` follows the mouse and does nothing on a touch screen.

## Properties

### Box model and layout

`display` (`block`, `inline`, `inline-block`, `flex`, `inline-flex`, `grid`, `inline-grid`, `flow-root`, `contents`,
`list-item`, `none`), `position` (`static`, `relative`, `absolute`, `fixed`), `top`, `right`, `bottom`, `left`, `inset`,
`z-index`, `box-sizing`, `width`, `height`, `min-*`, `max-*`, `aspect-ratio`, `margin`, `padding` (all sides and the
logical forms), `overflow` and `overflow-x`/`-y` (`visible`, `hidden`, `clip`, `scroll`, `auto`), `visibility`, `opacity`,
`vertical-align`, `object-fit`, `object-position`.

Percentages, `auto` margins (centring), negative margins and margin collapsing work as in Chrome.

`container-type` (`normal`, `size`, `inline-size`), `container-name` and the `container` shorthand
(`container: card / inline-size`) make an element a query container for `@container` rules and the `cq` units. Like in
Chrome, `size` and `inline-size` imply containment: the box becomes an independent formatting context (it contains its
floats and its children's margins do not collapse through it), and its content stops counting towards its size
(`inline-size`: its width in a flex row, a grid track, a float or an inline-block ignores what is inside; `size`: its height
too). It does not become the containing block of absolutely positioned descendants, nor a stacking context. A container
with `display: inline`, `contents`, `none` or a table part is not one.

### Flex and grid

`flex-direction`, `flex-wrap`, `flex-flow`, `flex`, `flex-grow`, `flex-shrink`, `flex-basis`, `order`, `gap`, `row-gap`,
`column-gap`, `justify-content`, `align-items`, `align-content`, `align-self`, `justify-items`, `justify-self`,
`place-content`, `place-items`, `place-self`.

`grid-template-columns`, `grid-template-rows`, `grid-template-areas`, `grid-template`, `grid`, `grid-auto-columns`,
`grid-auto-rows`, `grid-auto-flow`, `grid-row`, `grid-column`, `grid-area` and their `-start`/`-end` forms. Track sizes
can be lengths, percentages, `fr`, `auto`, `min-content`, `max-content`, `minmax()` and `fit-content()`, and `repeat()`
with a count, `auto-fill` or `auto-fit`. Named lines and areas work.

### Painting

- Backgrounds: `background-color`, `background-image` (`url()` and gradients, several layers), `background-position`,
  `background-size`, `background-repeat`, `background-origin`, `background-clip`, `background-attachment`, and the
  `background` shorthand.
- Gradients: `linear-gradient()`, `radial-gradient()`, `conic-gradient()` and the `repeating-` forms.
- Borders: `border` and every side, width, style and colour, `border-radius` (and each corner, elliptical radii too).
- `outline`, `outline-offset`.
- Shadows: `box-shadow` (outer and inset, several), `text-shadow`.
- `transform` and `transform-origin`: `translate`, `translateX/Y`, `rotate`, `scale`, `scaleX/Y`, `skew`, `skewX/Y` and
  `matrix`, in two dimensions.
- `cursor`, `pointer-events`, `user-select`.
- `content` on `::before`, `::after` and `::marker` (strings, `attr()`, quotes, `counter()` and `counters()`).

### Text

`color`, `font`, `font-family`, `font-size`, `font-weight`, `font-style`, `font-stretch`, `font-feature-settings`,
`font-kerning`, `line-height`, `letter-spacing`, `word-spacing`, `text-align`, `text-align-last`, `text-indent`,
`text-transform`, `text-decoration` (line, colour, style, thickness), `text-overflow` (`clip`, `ellipsis`), `white-space`,
`word-break`, `overflow-wrap` (`word-wrap`), `tab-size`, `direction`, `list-style`.

### Counters and list numbering

`counter-reset`, `counter-increment` and `counter-set` with `counter(name)`, `counter(name, style)` and `counters(name, ".")` in `content`, scoped and inherited as in CSS Lists 3: a counter lives in the element that resets it, its descendants and its following siblings, and a reset next to a sibling's counter of the same name replaces it, while a reset below it nests (so `counters()` can print `1.2.3`). `<ol>`, `<ul>` and `<menu>` reset the implicit `list-item` counter, `display: list-item` increments it, and `<ol start>`, `<ol reversed>` and `<li value>` move it, so `li::before { content: counter(list-item) }` agrees with the marker. Counter styles: `decimal`, `decimal-leading-zero`, `lower-alpha`, `upper-alpha`, `lower-latin`, `upper-latin`, `lower-roman`, `upper-roman`, `lower-greek`, `disc`, `circle`, `square` and `none`; the same names work for `list-style-type`. `::marker { content: ... }` replaces a marker's text. A value an alphabetic or roman style cannot show (zero, negative, past 3999) falls back to decimal. Not supported: `@counter-style`, a string or custom name as `list-style-type`, `reversed()` in `counter-reset`, and counters on `display: contents` elements.

A document that uses counters of its own is laid out in full whenever something in it changes, because a counter's value depends on everything before it. Plain lists keep the incremental path.

Text is shaped by the engine's text server, so complex scripts, right-to-left text and fallback fonts work as they do in
Godot's own controls. `-godot-text-rendering` picks bitmap or MSDF glyphs for drawing it (see below).

### Transitions and animations

`transition` (property, duration, delay, timing function, `transition-behavior`) and `animation` (name, duration, delay,
iteration count, direction, fill mode, play state, timing function) with `@keyframes`. Lengths, colours, numbers,
shadows, transforms and gradients' colours animate. Timing functions: `ease`, `linear`, `ease-in`, `ease-out`,
`ease-in-out`, `cubic-bezier()`, `steps()`. The `transitionend` and `animationend` events fire.

A transition starts when a computed value changes: a class toggled from script, `:hover`, `:active`, `:focus`, or a
`set_style()` call. Put the `transition` on the base rule, not on the `:hover` one, so that it plays in both directions.

### Custom properties

`--name: value` declared anywhere, read with `var(--name, fallback)`. They inherit. Declared on `:root` they are the
palette and spacing scale of the whole UI.

`@property --name { syntax: "<length>"; inherits: false; initial-value: 0px }` registers a typed custom property, as in the CSS Properties and Values API Level 1:

- `syntax` takes `*` (anything), or alternatives joined with `|` of `<length>`, `<number>`, `<percentage>`, `<length-percentage>`, `<color>`, `<image>`, `<url>`, `<integer>`, `<angle>`, `<time>`, `<resolution>`, `<transform-function>`, `<transform-list>`, `<custom-ident>` and keywords, with `+` (space separated list) or `#` (comma separated list) after a data type.
- The computed value is typed: `2em` becomes `40px` where the font size is 20 px (and a child that inherits it gets `40px`, not its own `2em`), `0.25turn` becomes `90deg`, `500ms` becomes `0.5s`, `calc()` is reduced, colours are resolved (`currentcolor` stays a keyword).
- A value that does not match the syntax (after `var()` substitution) is invalid at computed-value time and the property takes its initial value.
- `inherits: false` stops a child inheriting the value; it gets the initial value instead.
- A registration is ignored whole when `syntax` or `inherits` is missing or invalid, when a typed syntax has no `initial-value`, or when the `initial-value` does not match the syntax or depends on something else (`em`, `rem`, `currentcolor`, `var()`).
- Transitions and `@keyframes` animate a registered property by its type: an `<angle>` or `<length>` moves smoothly, a `<color>` blends, alternatives that differ in kind flip at 50%. This is the way to animate a gradient angle or colour stop (`background: linear-gradient(var(--angle), ...)` with `@keyframes { to { --angle: 360deg } }`), and `transition: all` includes registered properties. An unregistered custom property only flips at 50% in keyframes, and in a transition only with `transition-behavior: allow-discrete`.
- The values the animations produce reach every `var()` that reads the property and every descendant that inherits it, so an animated registration restyles the element and its inheriting subtree each frame; keep the animated property on a small subtree.
- Not supported: `CSS.registerProperty()` from script, and viewport units in an `initial-value` follow the view as it was when the stylesheet was read.

## Units and values

| Kind | Supported |
| --- | --- |
| Lengths | `px`, `em`, `rem`, `ex`, `ch`, `lh`, `vw`, `vh`, `vmin`, `vmax`, `%`, and the container units `cqw`, `cqh`, `cqi`, `cqb`, `cqmin`, `cqmax` |
| Grid | `fr` |
| Angles | `deg`, `rad`, `grad`, `turn` |
| Time | `s`, `ms` |
| Functions | `calc()`, `min()`, `max()`, `clamp()`, `var()`, `url()`, `attr()` in `content` |
| Colours | `#rgb`, `#rrggbb`, `#rrggbbaa`, named colours, `transparent`, `currentColor`, `rgb()`, `hsl()`, `hwb()`, `lab()`, `lch()`, `oklab()`, `oklch()`, `color-mix()`, `light-dark()` |
| Global keywords | `inherit`, `initial`, `unset` |

One CSS pixel is one pixel of the `HtmlView`. `rem` is the root element's font size, 16 px unless you set
`html { font-size: ... }`, so a UI written in `rem` scales by changing that one number. The `vw` and `vh` units are
relative to the view, not to the window.

## At-rules

| Rule | Notes |
| --- | --- |
| `@media` | `width`, `height`, `aspect-ratio`, `resolution`, `orientation`, `hover`, `pointer`, `prefers-color-scheme`, `prefers-reduced-motion`, range syntax (`width >= 800px`), `and`, `or`, `not`, and the Godot feature `input` below |
| `@container` | `@container [name] <condition>`: `width`, `height`, `inline-size`, `block-size`, `aspect-ratio` and `orientation` of the nearest ancestor query container (`min-`/`max-` forms and range syntax such as `(400px <= width < 800px)` work), `and`, `or`, `not`, nested `@container` rules. A condition that names `width` needs a `size` or `inline-size` container, one that names `height` a `size` container. Style and scroll-state queries do not match. See below |
| `@font-face` | `font-family`, `src: url(...)`, `font-weight`, `font-style`. WOFF2, WOFF, TTF and OTF files that Godot can load |
| `@keyframes` | Names, percentages, `from` and `to` |
| `@supports` | Property and value tests |
| `@import` | A stylesheet by path |
| `@property` | Registered custom properties: `syntax`, `inherits`, `initial-value`, typed, inherited or not, animatable |

### Container queries

A rule inside `@container` applies to an element when the nearest ancestor query container (with the given name, if the
rule has one, and containing the axes the condition reads) answers the condition. The container is the element's own
parent chain, never the element itself; a pseudo-element can query the element it belongs to. The size is the container's
content box.

Style depends on layout here, so a frame runs style, then layout, then restyles the descendants of the containers whose
answer changed, and lays out again, until nothing changes (a container's width never depends on what it contains, so
this ends; in practice it is as many rounds as there are nested containers that change). Nothing restyles when a
container's size changes but no condition of the stylesheet changes its answer for that container, unless a `cq` unit is in
use, which restyles that container's subtree on every size change. A container that is laid out for the first time starts
no transitions: the style it settles on is the one on show.

```css
.card-area { container: card / inline-size; }
.card { display: flex; flex-direction: column; }
@container card (min-width: 400px) {
  .card { flex-direction: row; }
}
.card .title { font-size: clamp(14px, 4cqi, 22px); }
```

A `cq` unit with no matching container falls back to the viewport (`cqw` is then 1% of the view's width). `cqh` and `cqb`
need a `size` container; `cqw` and `cqi` work with `inline-size` too.

## Godot extensions

### `<godot-slot>`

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

### `@media (input: gamepad)`

True while a joypad is connected, false otherwise. Use it to show button prompts and larger targets:

```css
.hint-keyboard { display: block; }
.hint-gamepad { display: none; }

@media (input: gamepad) {
	.hint-keyboard { display: none; }
	.hint-gamepad { display: block; }
	.btn { padding: 1rem 2rem; }
}
```

The query re-evaluates when a controller connects or disconnects. `(input: mouse)`, `(input: keyboard)` and
`(input: pointer)` are the opposite while a joypad is connected.

### `:-godot-gamepad`

Matches the focused element when focus was moved by gamepad navigation. Style it with something obvious, since a
controller has no pointer to say where you are:

```css
.btn:-godot-gamepad { outline: 3px solid #fff; outline-offset: 3px; }
```

### Gamepad navigation

With a gamepad, the `ui_up`, `ui_down`, `ui_left` and `ui_right` actions move focus to the nearest focusable element in
that direction (spatial navigation), and `ui_accept` activates the focused element, firing its `click`. Nothing needs to
be set up: any button, link, input or element with a `tabindex` is a target, and the arrangement on screen decides
where the focus goes, so a grid navigates as a grid.

- Give the screen a starting point: call `focus()` on the main button when it opens. `update_now()` first if the page was
  only just loaded.
- When nothing lies further in a direction, the event is not consumed and Godot's own focus navigation may take over. That
  lets a page hand focus to a Godot Control next to it.
- Elements with `display: none`, `visibility: hidden` or `disabled` are skipped.
- Tab and Shift+Tab move through the page in document order, with `tabindex` honoured.

## Speed of long lists

Rows that look alike are styled once. An element that no selector can tell apart from an earlier one (same tag, same
classes that a selector names, the same results of the attribute selectors and of `:nth-child()`, `:first-child` and the like,
the same ancestors, the same parent style) takes that element's style without matching a single selector, so a list
of 2,000 `<li>` rows costs a few dozen cascades, not 2,000. What defeats it, and costs the full cascade for that element:
an inline `style` attribute, a sibling combinator (`.a + .b`, `.a ~ .b`) that the element's cascade walked, `attr()` in a
declaration of an element rule, and any container query or `cq` unit in the stylesheets. Zebra striping with `:nth-child(odd)` does not.

### `-godot-text-rendering`

`-godot-text-rendering: auto | bitmap | msdf` (inherited) chooses which glyphs draw an element's text. Layout does not
change: the same boxes come out whichever you pick.

- `bitmap` draws the text server's atlas glyphs at the size they are drawn: hinted, crisp at 1x, and the best choice for
  small UI text. Under a `transform` that scales or rotates, they are resampled and go blurry, and a `font-size`
  transition rasterises a new atlas size on every frame.
- `msdf` draws multichannel signed distance field glyphs: one small atlas entry per glyph, sharp at any scale, rotation or
  animated size. Small text is a little softer than hinted bitmap.
- `auto` (the default) defers to the view's `text_rendering` property (project setting `html_ui/text/rendering`, which is
  `Auto` unless you change it). `Auto` there means: MSDF for text under a transform that scales, rotates or skews, for text
  whose `font-size` is animating, and for text at least `msdf_min_size` pixels on screen (its `font-size` times the scale
  above it; default 64, project setting `html_ui/text/msdf_min_size`); bitmap for the rest. Text under `transform: translate()`
  alone stays bitmap, and text switches to bitmap again when the animation ends.

```css
.title { font-size: 120px; }                         /* auto: large, so MSDF */
.card:hover { transform: scale(1.04); }              /* auto: the card's text is MSDF while it is scaled */
.fixed-pixel-label { -godot-text-rendering: bitmap; } /* never MSDF, even under a transform */
```

Text shadows, decorations and the selection highlight draw the same in both. The glyphs come from a copy of each face made
the first time it is needed (the font file's data is shared, so it is not loaded twice), rasterised at 48 px with a 16 px
range. It needs the advanced text server, which has MSDF support; the fallback server draws bitmap whatever you ask for.

## Not supported yet

If a stylesheet uses these, the declaration or rule is ignored, and the rest of the page works.

| Area | Missing |
| --- | --- |
| Layout | Multi-column layout, subgrid, masonry (floats, tables and `position: sticky` are supported) |
| Writing | Vertical writing modes, `ruby`, `text-orientation` |
| Effects | `filter`, `backdrop-filter`, `mix-blend-mode`, `clip-path`, `mask`, `text-stroke`, `box-reflect` |
| Transforms | 3D transforms (`perspective`, `rotateX`, `translateZ`, `preserve-3d`), the individual `translate`, `rotate` and `scale` properties |
| Selectors | `:has()`, `:visited` (never matches), `::first-line`, `::first-letter`, `::backdrop` |
| At-rules | `@container` style and scroll-state queries (size queries work), `@layer` (contents are ignored), `@scope`, `@starting-style`, `@view-transition` |
| Scrolling | `scroll-snap-*`, `scroll-behavior`, scroll-driven animations, styling of scrollbars |
| Forms | Most form control styling hooks: `appearance`, `accent-color`, `caret-color`, `resize`; `<select multiple>` and `size` (drawn as a drop-down), `reset` buttons, date/colour/file inputs, validation (`required`, `pattern`, `:invalid`) |
| Scripting | JavaScript. `<script>` elements, `javascript:` URLs and inline `onclick="..."` code do nothing. Use `on:click="_method"` instead, which names a GDScript method |
| Other | `@font-face` `unicode-range`, `env()`, `image-set()`, `<canvas>`, `<video>`, `<iframe>`, `<svg>` (use `<img>` with a raster image or a `<godot-slot>`) |

If you need one of them in a jam, there is nearly always a way around: a filter
is a pre-baked image or a `<godot-slot>` hosting a Godot Control with a shader. The
[Jam Cheatsheet](HTML-UI-Jam-Cheatsheet) has the common ones.

## See also

- [HTML UI](HTML-UI)
- [HTML UI Scripting](HTML-UI-Scripting)
- [HTML UI Jam Cheatsheet](HTML-UI-Jam-Cheatsheet)
- [CSS reference](https://developer.mozilla.org/en-US/docs/Web/CSS) (MDN)
