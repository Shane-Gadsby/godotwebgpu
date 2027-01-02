> **Coding agent?** Work from `HTML-UI-Agent-Guide.md` in this folder: its code, its CSS lists, and its API names are run against the engine by `tests/agent_guide/run.sh`. This page covers the same ground for people and is checked by hand; where they disagree, the guide wins.

What HTML and CSS an `HtmlView` understands, what it does not, and the extensions made for games.

The rule is: where something is supported it follows the CSS specification and Chrome's behaviour, and layout is checked
against Chrome by a test harness (`modules/html_ui/tests/parity/run.sh`, every fixture's boxes within 0.5 px of Chrome 159).
Where it is not supported, the declaration is ignored (the rest of the rule still applies), as in any browser, and
`HtmlView.get_css_warnings()` lists it. A rule, a selector, or a value that fails to parse is skipped without stopping the
rest of the stylesheet.

The engine is a recent browser's CSS with a short list of gaps, not a subset of CSS 2. What is missing is listed at the
end ([Not supported](#not-supported)). The things an older version of this page listed as missing all work now:
multi-column layout, subgrid, filters, masks, `clip-path`, 3D transforms, `:has()`, `@layer`, `@scope`, container queries,
view transitions, scroll snapping, scroll-driven animations, vertical writing, `<video>`, `<svg>`, date, and colour inputs
and form validation.

## HTML elements

Pages are parsed with a real HTML parser, so the usual shorthand works (omitted `<html>`, `<head>` and `<body>`, unquoted
attributes, void elements). Anything you would write in a UI works: `div`, `span`, `p`, `h1` to `h6`, `ul`, `ol`, `li`,
`a`, `button`, `img`, `input`, `textarea`, `select`, `label`, `header`, `nav`, `main`, `section`, `footer`, `strong`, `em`,
`kbd`, `br`, `hr`, `table` and its parts, `details`, `dialog`, `ruby`, and so on. Unknown tags are treated as inline
elements, except custom elements (a tag with a hyphen in its name), which are the hook for components
([Scripting](HTML-UI-Scripting#components)).

| Element | What it does |
| --- | --- |
| `<img>`, `<picture>` | Images from the project or `user://`: PNG, JPEG, WebP, BMP and SVG files, and any texture resource (`<img src="res://icon.tres">`; an `AtlasTexture` draws its region). `srcset`, `<source>`, `image-set()`, and `object-fit` work |
| `<svg>` | Inline SVG, drawn by the engine with its own attributes and the SVG presentation properties (`fill`, `stroke`, ...). Also as `<img src="a.svg">` and `url(a.svg)` |
| `<canvas>` | A bitmap you draw into from script: `get_canvas_image()` and `update_canvas()`, or `set_canvas_texture()` and `set_canvas_viewport()` to show a texture or a `SubViewport` (with `resize_to_box` the viewport is kept at the canvas box's size in device pixels). There is no `getContext("2d")` |
| `<video>`, `<audio>` | Played by the engine's own players, with a default control bar and `poster`, `autoplay`, `loop`, and `muted`; `play()` and `pause()` from script. Video is Ogg Theora (`.ogv`), the format Godot plays |
| `<iframe>` | A nested view, sized like a replaced element, with `srcdoc`, and `sandbox` mapped onto the nested view's limits. It loads only what the page is allowed to read, and nests only so deep |
| `<lottie src="...">` | A Lottie or dotLottie animation (`LottieTexture`), with state-machine events |
| `<godot-slot>`, `<godot-input>` | A box for a Godot `Control`, and the glyph of the key or button bound to an action (see [Godot extensions](#godot-extensions)) |
| `<dialog>`, `popover` | Modal and modeless dialogs (`show_modal()`, `close()`, `::backdrop`) and popovers (`popover`, `popovertarget`, `show_popover()`), both drawn in the top layer, with anchor positioning (`anchor-name`, `position-anchor`, `position-area`) |
| `<details>`, `<summary>` | A click on the summary toggles `open` and fires `toggle` |
| `<table>` and `display: table` | Automatic and fixed layout, `colspan`, `rowspan`, `border-spacing`, `border-collapse`, `caption-side`, column widths, and cell `vertical-align`. Two small differences from Chrome: an inline table's baseline matches only roughly, and a caption sits inside the table's border |
| `<template>` | The row of a `bind:for` or the body of a component |
| Form controls | See [Forms](#forms) |

`<img src="res://icons/sword.png">` and CSS `url()` values load images from the project. Relative paths resolve against
the file that names them.

There is no JavaScript: `<script>` elements, `javascript:` URLs, and inline `onclick="..."` code do nothing. Use `on:click`
and the other `on:<event>` attributes, which name a GDScript method ([Scripting](HTML-UI-Scripting#handling-events)).

### Presentational attributes

The old HTML attributes that style a page still work, mapped to CSS the way the HTML Rendering section and Chrome map them.
They count as author rules of specificity zero that come before every other author rule, so any rule in a stylesheet, any
`style=""` and any `set_style()` call overrides them, and a script that changes the attribute restyles the element.

| Element | Attributes |
| --- | --- |
| `body` | `bgcolor`, `background`, `text`, `link` (the colour of `a` elements with an `href`; `vlink` and `alink` are not read) |
| `table` | `bgcolor`, `background`, `border`, `cellspacing`, `cellpadding`, `rules`, `width`, `height`, `align` |
| `thead`, `tbody`, `tfoot`, `tr` | `bgcolor`, `background`, `align`, `valign`, `height` |
| `td`, `th` | `bgcolor`, `background`, `align`, `valign`, `width`, `height` (a zero is ignored), `nowrap`; the table's `border`, `cellpadding`, and `rules` give the cells their border and padding |
| `col`, `colgroup` | `width` |
| `caption` | `align` (`top`, `bottom`) |
| `div`, `p`, `h1` to `h6` | `align` |
| `img` | `width`, `height` (also the aspect ratio), `border`, `hspace`, `vspace`, `align` |
| `hr` | `width`, `size`, `align`, `color`, `noshade` |
| `font` | `color`, `size` (1 to 7, `+n`, `-n`), `face` |
| `ol`, `ul`, `li` | `type` |

Colours follow the legacy colour parser of the HTML standard (`bgcolor="ff8800"`, `"#f80"`, `"chucknorris"`). Lengths take
pixels or a percentage (`width="50%"`). `align="center"` on a `div`, `p`, or `<center>` also centres a block child with a
fixed width, such as a table, which Chrome does through `text-align: -webkit-center`. The table `frame` attribute, `bordercolor`,
`vlink`, `alink`, the body margin attributes, and `start`/`value` on lists (counters have their own page) are not read.
`align="middle"` on an `img` is `vertical-align: middle`, which Chrome places about a pixel differently.

## Selectors

| Kind | Supported |
| --- | --- |
| Basic | `*`, `div`, `.class`, `#id`, and compounds of them: `button.primary#play` |
| Attribute | `[a]`, `[a=v]`, `[a~=v]`, `[a\|=v]`, `[a^=v]`, `[a$=v]`, `[a*=v]`, with an optional `i` flag |
| Combinators | descendant (space), child `>`, next sibling `+`, later sibling `~` |
| Structure | `:root`, `:scope`, `:empty`, `:first-child`, `:last-child`, `:only-child`, `:first-of-type`, `:last-of-type`, `:only-of-type`, `:nth-child()`, `:nth-last-child()`, `:nth-of-type()`, `:nth-last-of-type()` (`2n+1`, `odd`, `even`, and `of <selector>`) |
| Logic | `:not()`, `:is()`, `:where()`, `:has()` (relative selectors: `.card:has(> img)`, `form:has(:invalid)`) |
| State | `:hover`, `:active`, `:focus`, `:focus-visible`, `:focus-within`, `:checked`, `:disabled`, `:enabled`, `:target`, `:link`, `:any-link`, `:placeholder-shown`, `:modal`, `:open`, `:popover-open`, `:indeterminate`, `:default` |
| Forms | `:required`, `:optional`, `:read-only`, `:read-write`, `:valid`, `:invalid`, `:user-valid`, `:user-invalid`, `:in-range`, `:out-of-range` |
| Language | `:lang()`, `:dir()` |
| Pseudo-elements | `::before`, `::after`, `::first-line`, `::first-letter`, `::placeholder`, `::selection`, `::search-text`, `::marker`, `::backdrop`, `::details-content`, `::-webkit-details-marker` (valid and matching nothing, as in Chrome 159), the scrollbar parts `::-webkit-scrollbar`, `-thumb`, `-track`, `-button` and `-corner`, the view transition pseudo-elements (`::view-transition-group()` and the rest), and the parts of form controls (below) |
| Nesting | CSS nesting with `&`: `.btn { &:hover { ... } }` |
| Components | `:host` and `:host()` inside a component's own `<style>` (see [Scripting](HTML-UI-Scripting#components)) |
| Godot | `:-godot-gamepad`, `:-godot-device()`, `:-godot-inert`, `:-godot-dragging`, `:-godot-drop-target`, `:-godot-holding`, `:-godot-dark`; the full list, with the form-control parts, comes from `godot --headless --path <project> --html-ui-web-types -` |

`:focus-visible` matches focus that came from the keyboard or a gamepad, and not a mouse click on a button, which is what
you want for focus rings. As in Chrome, the next key after a click (not one held with Ctrl, Alt, or Meta) shows the ring of
the element that has the focus. A game that wants only navigation keys to do that sets `HtmlView.focus_visible_keys` to
`FOCUS_VISIBLE_KEYS_NAVIGATION`. A keyboard-focused control gets a default ring, the user agent's `:focus-visible { outline: 2px solid ... }`;
`outline: none` (or `outline: 0`) on it removes the ring, as in a browser, so give the control another focus look when you do.
`:hover` follows the mouse and does nothing on a touch screen. `:visited` is accepted and never matches, as in a browser that
hides history from pages.

A selector this engine does not know makes its rule invalid and the rule is skipped, with a warning. The pseudo-classes it
does not have are listed under [Not supported](#not-supported).

## Properties

### Box model and layout

`display` (`block`, `inline`, `inline-block`, `flex`, `inline-flex`, `grid`, `inline-grid`, `flow-root`, `contents`,
`list-item`, `table` and its parts, `ruby` and its parts, `none`), `position` (`static`, `relative`, `absolute`, `fixed`,
`sticky`), `float` and `clear`, `top`, `right`, `bottom`, `left`, `inset`, `z-index`, `box-sizing`, `width`, `height`,
`min-*`, `max-*`, `aspect-ratio`, `margin`, `padding` (all sides and the logical forms), `overflow` and `overflow-x`/`-y`
(`visible`, `hidden`, `clip`, `scroll`, `auto`), `visibility`, `opacity`, `vertical-align`, `object-fit`,
`object-position`, `contain`, `content-visibility` (`auto` skips the layout and paint of what is off screen), and
`contain-intrinsic-size`.

`width`, `height`, `min-*`, and `max-*` (and the logical `inline-size` and `block-size` forms) take `stretch`, and its old spelling `-webkit-fill-available`, which makes the
margin box fill the containing block: `max-block-size: stretch` caps a panel at the height of its container. For an absolutely positioned box the insets come off too,
and a block in normal flow counts a top or bottom margin only where it cannot collapse with its parent's, as Chrome does. Where the container has no definite height, `stretch`
on `height` is `auto` and on `max-height` is `none`. `clip: rect(top, right, bottom, left)` clips an absolutely positioned box and its content to the rectangle (each edge a
length or `auto`, measured from the border box's corner), which is how a "visually hidden" utility hides text that a screen reader still reads. On any other box it has no effect.

Percentages, `auto` margins (centring), negative margins, and margin collapsing work as in Chrome. Sticky boxes stick to
their nearest scroll container, or to the view.

Multi-column layout: `columns`, `column-count`, `column-width`, `column-gap`, `column-rule`, `column-fill`, `column-span`,
`break-before`, `break-after`, `break-inside`, and `box-decoration-break`.

`container-type` (`normal`, `size`, `inline-size`), `container-name`, and the `container` shorthand
(`container: card / inline-size`) make an element a query container for `@container` rules and the `cq` units. Like in
Chrome, `size` and `inline-size` imply containment: the box becomes an independent formatting context (it contains its
floats and its children's margins do not collapse through it), and its content stops counting towards its size
(`inline-size`: its width in a flex row, a grid track, a float, or an inline-block ignores what is inside; `size`: its height
too). It does not become the containing block of absolutely positioned descendants, nor a stacking context. A container
with `display: inline`, `contents`, `none`, or a table part is not one.

### Flex and grid

`flex-direction`, `flex-wrap`, `flex-flow`, `flex`, `flex-grow`, `flex-shrink`, `flex-basis`, `order`, `gap`, `row-gap`,
`column-gap`, `justify-content`, `align-items`, `align-content`, `align-self`, `justify-items`, `justify-self`,
`place-content`, `place-items`, `place-self`.

`grid-template-columns`, `grid-template-rows`, `grid-template-areas`, `grid-template`, `grid`, `grid-auto-columns`,
`grid-auto-rows`, `grid-auto-flow`, `grid-row`, `grid-column`, `grid-area`, and their `-start`/`-end` forms. Track sizes
can be lengths, percentages, `fr`, `auto`, `min-content`, `max-content`, `minmax()` and `fit-content()`, and `repeat()`
with a count, `auto-fill`, or `auto-fit`. Named lines and areas work. `grid-template-columns: subgrid` and
`grid-template-rows: subgrid` line a nested grid up with its parent's tracks (with the parent's line names and gaps), and
`grid-template-rows: masonry` (also `display: grid-lanes`) packs items into the shortest column.

Anchor positioning: `anchor-name`, `anchor-scope`, `position-anchor`, `position-area`, `position-try-fallbacks`,
`position-try-order`, `position-visibility`, `@position-try`, `anchor()`, and `anchor-size()`.

### Painting

- Backgrounds: `background-color`, `background-image` (`url()`, `image-set()`, gradients and `shader()`, several layers),
  `background-position`, `background-size`, `background-repeat`, `background-origin`, `background-clip`,
  `background-attachment`, `background-blend-mode`, and the `background` shorthand.
- Any texture resource as an image (`url(res://icon.tres)`, `<img src="res://icon.tres">`). An `AtlasTexture` draws its
  region, and its `filter_clip` keeps neighbouring sprites out of its edges.
- Gradients: `linear-gradient()`, `radial-gradient()`, `conic-gradient()`, and the `repeating-` forms.
- Borders: `border` and every side, width, style and colour, `border-radius` (and each corner, elliptical radii too).
  `border-image` and its longhands (a nine-slice from a picture or a gradient), which is what a Godot `StyleBoxTexture`
  becomes.
- `outline`, `outline-offset`. `outline: 5px auto -webkit-focus-ring-color` (a reset or daisyUI writes it) is taken: `auto` draws a solid ring and `-webkit-focus-ring-color` is Chrome's colour for it (`rgb(16, 16, 16)`, `rgb(238, 238, 238)` under `color-scheme: dark`).
- `will-change`: as far as it shows in a browser. A list that names `opacity`, `transform`, `translate`, `rotate`, `scale`, `filter`, `backdrop-filter`, `perspective`, `mask`, `clip-path`, `mix-blend-mode`, `isolation`, `contain`, `position`, or `transform-style` makes the element a stacking context, and the ones that make a transform, filter, perspective, or containment also make it the containing block of its absolute and fixed descendants, the same as Chrome. There is no layer to prepare, so nothing else changes.
- Shadows: `box-shadow` (outer and inset, several), `text-shadow`.
- Effects: `filter` (`blur()`, `brightness()`, `contrast()`, `drop-shadow()`, `grayscale()`, `hue-rotate()`, `invert()`,
  `opacity()`, `saturate()`, `sepia()`), `backdrop-filter`, `mix-blend-mode`, `isolation`, `clip-path` (`inset()`,
  `circle()`, `ellipse()`, `polygon()`, `path()` and geometry boxes), `mask`, and `mask-image` with its longhands and
  `mask-border`, `-webkit-text-stroke`, `-webkit-text-fill-color`, `paint-order`, and `-webkit-box-reflect`. Each of these
  costs extra GPU passes, so use a few, not one per row ([Agent guide](HTML-UI-Agent-Guide.md), section 6).
- `transform` and `transform-origin`: `translate`, `translateX/Y`, `rotate`, `scale`, `scaleX/Y`, `skew`, `skewX/Y` and
  `matrix`, and the 3D functions (`translateZ`, `rotateX/Y/Z`, `scale3d()`, `matrix3d()`, `perspective()`), the
  individual `translate`, `rotate` and `scale` properties, and `perspective`, `perspective-origin`, `transform-style:
  preserve-3d` and `backface-visibility`. Motion along a path: `offset-path`, `offset-distance`, `offset-rotate`.
- `interpolate-size` (`allow-keywords` lets `height`, `width`, `min-*`, `max-*`, and `flex-basis` animate to and from `auto`, `min-content`, `max-content` and `fit-content`), `field-sizing: content` (inputs of text-like types, textareas, and single-line selects take the size of what they show), `cursor`, `pointer-events`, `user-select` (`none`, `text`, and `all` decide what the mouse and touch selections take, see `HtmlView.mouse_text_selection`), `touch-action`, `appearance`, `accent-color`, `caret-color`, `resize`,
  `color-scheme`.
- `content` on `::before`, `::after` and `::marker` (strings, `attr()`, quotes, `counter()`, and `counters()`).

### Text

`color`, `font`, `font-family`, `font-size`, `font-weight`, `font-style`, `font-stretch`, `font-feature-settings`,
`font-variation-settings`, `font-variant` and its longhands (`-caps`, `-ligatures`, `-numeric`, `-east-asian`,
`-position`), `font-kerning`, `line-height`, `letter-spacing`, `word-spacing`, `text-align`, `text-align-last`,
`text-indent`, `text-transform`, `text-decoration` (line, colour, style, thickness), `text-underline-offset`,
`text-emphasis`, `text-overflow` (`clip`, `ellipsis`), `white-space`, `word-break`, `line-break`, `overflow-wrap`
(`word-wrap`), `hyphens` (with hyphenation dictionaries), `text-wrap` (`balance`, `pretty`, `nowrap`), `-webkit-line-clamp`
and `line-clamp`, `tab-size`, `quotes`, `direction`, `unicode-bidi`, `list-style`.

Vertical text and East Asian typography: `writing-mode` (`vertical-rl`, `vertical-lr`), `text-orientation`,
`text-combine-upright`, and ruby annotations (`<ruby>`, `<rt>`, `<rp>`, `ruby-position`, `ruby-align`).

### Counters and list numbering

`counter-reset`, `counter-increment`, and `counter-set` with `counter(name)`, `counter(name, style)` and `counters(name, ".")` in `content`, scoped and inherited as in CSS Lists 3: a counter lives in the element that resets it, its descendants and its following siblings, and a reset next to a sibling's counter of the same name replaces it, while a reset below it nests (so `counters()` can print `1.2.3`). `<ol>`, `<ul>`, and `<menu>` reset the implicit `list-item` counter, `display: list-item` increments it, and `<ol start>`, `<ol reversed>` and `<li value>` move it, so `li::before { content: counter(list-item) }` agrees with the marker. Counter styles: `decimal`, `decimal-leading-zero`, `lower-alpha`, `upper-alpha`, `lower-latin`, `upper-latin`, `lower-roman`, `upper-roman`, `lower-greek`, `disc`, `circle`, `square`, and `none`; the same names work for `list-style-type`. `::marker { content: ... }` replaces a marker's text. `@counter-style` defines more (`system`, `symbols`, `additive-symbols`, `range`, `fallback`, `extends`, ...), `list-style-type` takes a string or `symbols()`, and `reversed()` in `counter-reset` counts a list down. A value an alphabetic or roman style cannot show (zero, negative, past 3999) falls back to decimal, or to the style's `fallback`.

A document that uses counters of its own is laid out in full whenever something in it changes, because a counter's value depends on everything before it. Plain lists keep the incremental path.

Text is shaped by the engine's text server, so complex scripts, right-to-left text and fallback fonts work as they do in
Godot's own controls. `-godot-text-rendering` picks bitmap or MSDF glyphs for drawing it (see below).

### Transitions and animations

`transition` (property, duration, delay, timing function, `transition-behavior`) and `animation` (name, duration, delay,
iteration count, direction, fill mode, play state, timing function) with `@keyframes`. Lengths, colours, numbers,
shadows, transforms (including 3D ones), filters, clip paths, and gradients' colours animate. Timing functions: `ease`,
`linear`, `ease-in`, `ease-out`, `ease-in-out`, `cubic-bezier()`, `steps()`. The `transitionend` and `animationend`
events fire.

A transition starts when a computed value changes: a class toggled from script, `:hover`, `:active`, `:focus`, or a
`set_style()` call. Put the `transition` on the base rule, not on the `:hover` one, so that it plays in both directions.
`transition-behavior: allow-discrete` lets `display` take part, and `@starting-style` gives an element
that appears (or a `<dialog>` or popover that opens) the style to start from, so it can fade in.

Scroll-driven animations: `animation-timeline: scroll()` and `view()`, the named `scroll-timeline` and `view-timeline`
(with `timeline-scope`), and `animation-range`.

View transitions: `view-transition-name`, `@view-transition`, the `::view-transition-*` pseudo-elements, and
`HtmlView.start_view_transition()` morph or cross-fade between two states of the page.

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
| Lengths | `px`, `em`, `rem`, `ex`, `ch`, `cap`, `ic`, `lh`, `rlh`, `vw`, `vh`, `vi`, `vb`, `vmin`, `vmax` (and the `s`, `l`, and `d` variants such as `dvh`), `%`, the absolute `cm`, `mm`, `Q`, `in`, `pt`, `pc`, and the container units `cqw`, `cqh`, `cqi`, `cqb`, `cqmin`, `cqmax` |
| Grid | `fr` |
| Angles | `deg`, `rad`, `grad`, `turn` |
| Time | `s`, `ms` |
| Functions | `calc()`, `min()`, `max()`, `clamp()`, `round()`, `var()`, `url()`, `env()`, `attr()` in `content`, `calc-size()` (in `width`, `height`, `min-*`, `max-*` and `flex-basis`), `sibling-index()` and `sibling-count()` (as a number in `calc()` or where a number is taken) |
| Colours | `#rgb`, `#rrggbb`, `#rrggbbaa`, named colours, `transparent`, `currentColor`, `rgb()`, `hsl()`, `hwb()`, `lab()`, `lch()`, `oklab()`, `oklch()`, `color-mix()`, `light-dark()` |
| Global keywords | `inherit`, `initial`, `unset` |

One CSS pixel is one pixel of the `HtmlView`. `rem` is the root element's font size, 16 px unless you set
`html { font-size: ... }`, so a UI written in `rem` scales by changing that one number. The `vw` and `vh` units are
relative to the view, not to the window.

## At-rules

| Rule | Notes |
| --- | --- |
| `@media` | `width`, `height`, `aspect-ratio`, `resolution`, `orientation`, `hover`, `pointer`, `any-hover`, `any-pointer`, `prefers-color-scheme`, `prefers-reduced-motion`, `prefers-contrast`, `forced-colors`, `dynamic-range`, `color-gamut`, range syntax (`width >= 800px`), `and`, `or`, `not`, and the Godot features `input` and `-godot-prefers-reduced-sound` below |
| `@container` | `@container [name] <condition>`: `width`, `height`, `inline-size`, `block-size`, `aspect-ratio`, and `orientation` of the nearest ancestor query container (`min-`/`max-` forms and range syntax such as `(400px <= width < 800px)` work), `and`, `or`, `not`, nested `@container` rules. A condition that names `width` needs a `size` or `inline-size` container, one that names `height` a `size` container. Style and scroll-state queries do not match. See below |
| `@font-face` | `font-family`, `src: url(...)`, `font-weight`, `font-style`, `unicode-range`. WOFF2, WOFF, TTF, and OTF files that Godot can load |
| `@keyframes` | Names, percentages, `from`, and `to` |
| `@supports` | Property and value tests, `selector()`, `and`, `or`, `not` |
| `@import` | A stylesheet by path, with an optional `layer()`, `supports()`, and media condition |
| `@layer` | Named and anonymous layers, ordered by the first statement, as in the cascade layers specification |
| `@scope` | `@scope (.a) to (.b) { ... }` with proximity and `:scope` |
| `@starting-style` | The style an element transitions from when it appears (see Transitions above) |
| `@view-transition`, `@position-try`, `@counter-style` | As their features above |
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

## Scrolling

`overflow: auto` and `scroll` boxes scroll with the wheel, touch drag (with inertia) and the arrow keys, and
`scrollbar-width`, `scrollbar-color`, and `scrollbar-gutter` size and colour the bars. The scrollbar parts take style too
(`::-webkit-scrollbar`, `::-webkit-scrollbar-thumb`, `::-webkit-scrollbar-track`, `::-webkit-scrollbar-button`,
`::-webkit-scrollbar-corner`). `scroll-behavior: smooth`, `overscroll-behavior`, `scroll-padding` and `scroll-margin`
work, and so does scroll snapping: `scroll-snap-type`, `scroll-snap-align`, `scroll-snap-stop`, with the
`scrollsnapchange` and `scrollsnapchanging` events. Scroll anchoring works as in Chrome: content that changes above what a
scroll container is showing (a line inserted above, an image that loads) does not move what is being read, and
`overflow-anchor: none` turns it off for a container or a box. `-godot-scroll-follow: end` keeps a container at its end as
content is added, until the user scrolls away from the end. `position: sticky` sticks to the nearest scroll container. For
scroll-driven animation see [Transitions and animations](#transitions-and-animations).

## Forms

Form controls are drawn by the view and styled by CSS, with the native look as the default and `appearance: none` to take
it away. They have parts that take style, named as the browsers name them (`::-webkit-slider-thumb`,
`::-webkit-progress-value`, `::file-selector-button`, `::picker(select)`, ...) or with a `::-godot-*` name from
`--html-ui-web-types`.

| Control | Notes |
| --- | --- |
| `<input>` | Types `text`, `password`, `number`, `email`, `search`, `url`, `tel`, `checkbox`, `radio`, `range`, `button`, `submit`, `reset`, `date`, `time`, `datetime-local`, `month`, `week`, `color`, and `file`. Date fields are typed field by field, take their order and words from the operating system's locale, and open a calendar (a time picker, a month and week picker); `color` opens a colour picker; `file` shows the chosen name and asks the game for the dialog (`file_dialog_requested`, `set_files()`), or takes files dropped on it |
| `<select>` | A drop-down picker drawn in the page in the top layer, with type-ahead, keyboard, and gamepad use. `multiple` and `size` make a list box. `appearance: base-select` makes the button and the picker the author's to style |
| `<textarea>` | Caret, selection, clipboard, undo, the IME, and the virtual keyboard; `resize` works |
| `<datalist>` | The suggestions of a field whose `list` names it |
| `<progress>`, `<meter>` | Fill by what they measure |
| Validation | `required`, `minlength`, `maxlength`, `pattern`, `min`, `max`, `step`, and the type of the field. `:valid`, `:invalid`, `:required`, `:optional`, `:in-range`, `:out-of-range`, `:user-invalid`; `check_validity()` and `set_custom_validity()`; a form with an invalid control is not submitted, and the control is focused and says why |

## Godot extensions

### `<godot-slot>`

A box in the page that hosts a normal Godot `Control`. It is an ordinary box for CSS (size, margin, flex item, `display: none`
to hide it); the way to fill it is in [Scripting](HTML-UI-Scripting#godot-slot).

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

The query re-evaluates when a controller connects or disconnects. `(input: mouse)`, `(input: keyboard)`, and
`(input: pointer)` are the opposite while a joypad is connected.

### `:-godot-gamepad`

Matches the focused element when focus was moved by gamepad navigation. Style it with something obvious, since a
controller has no pointer to say where you are:

```css
.btn:-godot-gamepad { outline: 3px solid #fff; outline-offset: 3px; }
```

### Gamepad navigation

With a gamepad, the `ui_up`, `ui_down`, `ui_left`, and `ui_right` actions move focus to the nearest focusable element in
that direction (spatial navigation), and `ui_accept` activates the focused element, firing its `click`. Nothing needs to
be set up: any button, link, input, or element with a `tabindex` is a target, and the arrangement on screen decides
where the focus goes, so a grid navigates as a grid.

- Give the screen a starting point: call `focus()` on the main button when it opens. `update_now()` first if the page was
  only just loaded.
- When nothing lies further in a direction, the event is not consumed and Godot's own focus navigation may take over. That
  lets a page hand focus to a Godot Control next to it.
- Elements with `display: none`, `visibility: hidden` or `disabled` are skipped.
- Tab and Shift+Tab move through the page in document order, with `tabindex` honoured.
- `nav-up`, `nav-down`, `nav-left`, and `nav-right` (`auto` or `#id`, the CSS UI 4 draft properties) say where a direction goes from an
  element. A target that is missing, hidden, disabled or inert is no answer, and the direction goes by position.

### Godot properties

| Property | What it does |
| --- | --- |
| `-godot-focus-group`, `-godot-focus-wrap` | Keep arrow and D-pad focus inside a group, and wrap it at the ends |
| `-godot-scroll-follow` | `end`: a scroll container stays at its end as content is added (a log, a chat) until the user scrolls away, and follows again when they scroll back to the end |
| `-godot-hold-duration` | Hold-to-confirm: `on:holdcomplete` fires after the time, and `var(--hold-progress)` runs from 0 to 1 |
| `-godot-typewriter`, `-godot-typewriter-speed`, `-godot-typewriter-pauses`, `-godot-text-effect` | Text that types itself, and per-glyph effects such as `wave` |
| `-godot-sound-hover`, `-press`, `-focus`, `-open`, `-close`, `-change`, `-drag`, `-drop`, `-error`, `-type`, `-godot-sound-volume`, `-godot-sound-pitch` | Cues of an `HtmlSoundTheme` |
| `-godot-haptic` | Rumble on activation by a gamepad: a preset (`tick`, `light`, `medium`, `heavy`, `rumble`) |
| `-godot-stylebox`, `-godot-material`, `-godot-material-margin`, `-godot-shader-params`, `shader()` | Engine art: a `StyleBox` or a material as an element's look, and a `.gdshader` as a background, mask, or border image |
| `-godot-effect` | `glow(<radius> <colour>)`, `dissolve(<n>)`, `shine(<n>)`, `colorize(<n>)`, `crt(<n>)`: a built-in shader on the element and what is inside it, on the `-godot-material` layer; a shorthand for `-godot-material`, `-godot-shader-params` and `-godot-material-margin`, so the numbers and the colour animate |
| `-godot-outline` | `<width> <colour>`: a ring round the glyphs of the text and the raster pictures of the element and what is inside it, drawn in one pass with no filter group; inherited, and the width and the colour animate |
| `-godot-edge-color` | A 1 px ring on the border box edge, under the content (the built-in form controls use it) |
| `-godot-text-rendering` | Bitmap or MSDF glyphs (below) |
| `--theme-<Type>-<item>` | Reads an item of the project's Godot `Theme` (`Theme.stylesheet` goes the other way) |

### `-godot-text-rendering`

`-godot-text-rendering: auto | bitmap | msdf` (inherited) chooses which glyphs draw an element's text. Layout does not
change: the same boxes come out whichever you pick.

- `bitmap` draws the text server's atlas glyphs at the size they are drawn: hinted, crisp at 1x, and the best choice for
  small UI text. Under a `transform` that scales or rotates, they are resampled and go blurry, and a `font-size`
  transition rasterises a new atlas size on every frame.
- `msdf` draws multichannel signed distance field glyphs: one small atlas entry per glyph, sharp at any scale, rotation, or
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

Text shadows, decorations, and the selection highlight draw the same in both. The glyphs come from a copy of each face made
the first time it is needed (the font file's data is shared, so it is not loaded twice), rasterised at 48 px with a 16 px
range. It needs the advanced text server, which has MSDF support; the fallback server draws bitmap whatever you ask for.

## Speed of long lists

Rows that look alike are styled once. An element that no selector can tell apart from an earlier one (same tag, same
classes that a selector names, the same results of the attribute selectors and of `:nth-child()`, `:first-child` and the like,
the same ancestors, the same parent style) takes that element's style without matching a single selector, so a list
of 2,000 `<li>` rows costs a few dozen cascades, not 2,000. What defeats it, and costs the full cascade for that element:
an inline `style` attribute, a sibling combinator (`.a + .b`, `.a ~ .b`) that the element's cascade walked, `attr()` in a
declaration of an element rule, and any container query or `cq` unit in the stylesheets. Zebra striping with `:nth-child(odd)` does not.

## Not supported

A declaration, rule, or selector with one of these is dropped, `get_css_warnings()` says so, and the rest of the page works. Everything an earlier version of this page listed here (multi-column layout, subgrid, filters, `backdrop-filter`, `mix-blend-mode`, `clip-path`, masks, 3D transforms, and the individual transform properties, `:has()`, `::first-line`, `::first-letter`, `::backdrop`, `@layer`, `@scope`, `@starting-style`, `@view-transition`, scroll snapping, `scroll-behavior`, scroll-driven animations, scrollbar styling, `appearance`, `accent-color`, `caret-color`, `resize`, list boxes, reset buttons, date, colour and file inputs, validation, vertical writing modes, `ruby`, `@font-face` `unicode-range`, `env()`, `image-set()`, `<canvas>`, `<video>`, `<iframe>`, and `<svg>`) works now.

| Missing | Instead |
| --- | --- |
| `zoom` | Scale with `transform`. |
| `text-box-trim`, `text-box-edge`, `initial-letter`, `text-autospace`, `hanging-punctuation`, `text-justify`, `font-synthesis`, `font-optical-sizing`, `font-size-adjust`, `font-palette` | Use another font or adjust the line height. |
| `corner-shape` | Use `border-radius` or `clip-path`. |
| `shape-outside`, `shape-margin` | Text does not wrap around a shape. |
| `text-rendering` (silently, like `-webkit-font-smoothing`), `empty-cells`, `image-orientation`, `font-variant-alternates`, `font-variant-emoji`, `print-color-adjust`, `scroll-initial-target`, `overlay`, `text-size-adjust`, `-webkit-font-smoothing`, `-webkit-tap-highlight-color`, `-webkit-overflow-scrolling` | Nothing: the engine decides, or the property is for a browser feature this engine does not have. |
| SVG-only properties (`flood-color`, `lighting-color`, `stop-color`, `dominant-baseline`, `text-anchor`, ...) | They are not CSS properties of an HTML page. An inline `<svg>` is drawn with its own attributes. |
| `if()`, `random()` | Pass the value as a custom property. |
| `sin()`, `cos()`, `abs()`, `sign()`, `mod()`, `pow()`, `hypot()`, and the other math functions beyond `calc()`, `min()`, `max()`, `clamp()`, and `round()` | Compute the value in script. |
| Relative colour syntax (`rgb(from red r g b)`) and `contrast-color()` | Use `color-mix()`. |
| `attr()` outside `content` | Use a custom property. |
| `cross-fade()`, `paint()`, `element()` | Use an image or a `-godot-material`. |
| `@container style()` and `scroll-state()` queries, `container-type: scroll-state` | Use a script and a class. (Size queries work.) |
| `display: masonry`, `inset-area` | `grid-template-rows: masonry` (or `display: grid-lanes`), and `position-area`. |
| `scroll-marker-group`, `reading-flow`, `overflow-clip-margin`, `animation-composition`, `view-transition-class`, `transform-box`, `margin-trim` | Not available. |
| `::part()`, `::slotted()`, `:state()`, `:fullscreen`, `:picture-in-picture`, the media-state pseudo-classes (`:muted`, `:seeking`, ...), `:defined`, `:nth-col()`, `text-decoration-skip-ink` | Not available. |
| `:visited`, `:autofill`, `:host` in a page | Accepted and never match. |
| `text-stroke` without the prefix | `-webkit-text-stroke`, which works. |
| The line of a `text-decoration` under `<sup>` and `<sub>` inside | It moves up or down with their text. Chrome keeps it level. |
| `@namespace`, `@page`, `@font-feature-values`, `@font-palette-values`, `@custom-media`, `@function` | Not available. A `prefers-reduced-sound` media feature does not exist either: use `-godot-prefers-reduced-sound`. |
| JavaScript: `<script>` elements, `javascript:` URLs, and inline `onclick="..."` code | `on:click="_method"`, which names a GDScript method |

HTML's `command` and `commandfor` attributes also do nothing: use `popovertarget`, or `on:click` with `show_modal()`.

If you need one of these in a jam, there is nearly always a way around: a filter-like effect that the engine lacks is a
pre-baked image or a `<godot-slot>` hosting a Godot Control with a shader. The [Jam Cheatsheet](HTML-UI-Jam-Cheatsheet)
has the common ones.

## See also

- [HTML UI](HTML-UI)
- [HTML UI Scripting](HTML-UI-Scripting)
- [HTML UI Jam Cheatsheet](HTML-UI-Jam-Cheatsheet)
- [CSS reference](https://developer.mozilla.org/en-US/docs/Web/CSS) (MDN)
