# html_ui: native HTML + CSS UI for Godot

The plan and its reasoning are the board doc `html-css-ui-recommendation` (`pb doc html-css-ui-recommendation`).
This file is the working contract for the people (and agents) building it. Agents *using* it read `docs/HTML-UI-Agent-Guide.md`, which every
change a page or script author could notice updates in the same commit (`tests/agent_guide/run.sh` checks it).

## Decisions taken (recommended defaults from the plan)

- D1: native C++, no Rust. lexbor (C, Apache-2.0) parses HTML only; the CSS tokenizer/parser is ours (CSS Syntax 3),
  because the editor needs exact source spans.
- D2: module `html_ui`; node `HtmlView` (a Control); resources `HtmlDocument` (`.html`) and `CssStyleSheet` (`.css`);
  element handle `HtmlElement` (RefCounted: view + node id + generation); event object `HtmlEvent`; slot tag
  `<godot-slot name="...">`; handler attribute `on:click="_method"` (any event type after `on:`).
- D3: tables are done (layout/table_layout.cpp: auto and fixed layout, spans, captions, border-collapse; anonymous table boxes in
  box_tree.cpp) and so are floats (layout/block_layout.cpp, inline_layout.cpp) and position: sticky (layout/sticky_layout.cpp).
- D4: no GDScript parser changes in v1.
- D5: fork-only for now, but kept self-contained in this module plus small tagged hooks.

## Pipeline

```
.html text --lexbor--> Dom (dom/)            .css text --css_parser--> CssStyleSheetData (css/)
                 \______________________ StyleEngine (style/) _____________/
                                         | StyleResult (ComputedStyle per element)
                                     LayoutEngine (layout/) -> LayoutTree (boxes, lines, text fragments)
                                         |
                              build_display_list (paint/) -> DisplayList -> canvas items (view/)
```

`HtmlView` (view/) owns one `Dom`, `StyleEngine`, `StyleResult`, `LayoutTree`, `DisplayList`. Each frame where something
is dirty it runs style -> layout -> paint in that order, only the stages that are dirty. Input events are hit-tested
against the LayoutTree and dispatched through the DOM (capture, target, bubble).

### Style sharing (style/style_engine.cpp)

Two layers, both exact (a shared style is always the one the cascade would have computed; `[HtmlUI][StyleSharing]` styles
random pages with sharing on and off and compares every computed value).

1. **By cascade result:** elements whose winning declarations are the same, under the same parent style, share one
   computed style (`shared_styles`: a donor slot of the style pool, see "Pooled computed styles with copy on write").
2. **By fingerprint, without matching:** an element every selector reads the same as an earlier one takes its style
   before any selector is matched. The fingerprint (`FpNode`, interned by exact comparison, chained through the ancestors, so
   cousins under alike parents share too) holds what the matcher can read: the tag, the id and the classes only when a
   selector names them, the state bits selectors test, and the result of each attribute selector and each pseudo-class
   that reads the tree (`:nth-child`, `:first-child`, `:empty`, `:disabled`, `:lang`...), asked of the element itself
   (the "leaves"; a leaf is only asked of elements its compound could match), plus the element's presentational hint text
   (`css_presentational_hints()`, which includes what a table or the body passes down), interned. The one thing it cannot hold is what a
   sibling combinator (`+`, `~`) reads of the previous siblings: a cascade that walked one is never taken as a donor
   (`css_selector_sibling_combinator_steps()`), so such an element always matches. Not shared at all: elements with an inline
   style, any element when a declaration uses `attr()` in an element rule, when the stylesheets have container queries or `cq`
   units (a container's size is not in a fingerprint). A fingerprint holds the indexes of the leaves the element matches (a sorted
   list, usually empty), so the number of leaves is not capped (it was 256, past which element sharing went off).

`sibling-index()` and `sibling-count()` (task 639) are the one thing a cascade reads of the tree besides the leaves: the key of a shared style
(layer 1) adds the numbers a winning declaration reads (the count alone for every item of a list, the place and the count when both are read), and an
element whose cascade names either is never entered in the fingerprint table (layer 2). A number brought in through `var()` (a custom property that
holds the function, which every element that reads it counts for itself) makes the element's style its own (`CascadeResult::tree_counts` bit 4).

Both tables are bounded by the page, not by a fixed number, and let go of their oldest entries when full (task 689): `shared_styles` at
the node count plus 64, `element_shares` at twice that plus 128. An entry carries `stamp`, a tick set when it is made and at each hit; a
full table drops the entries whose donor is gone, then the oldest (an entry no element is on first among equal ages) down to three
quarters of its bound, and the donors it lets go of are freed at the frame's end as before. The tables used to empty whole at 4,096 and
8,192 entries, live ones with the dead (every live element then ran the cascade again in a burst), and the stale donors kept in between
could push the pool past the compaction rule (a full restyle at twice the node count). A full restyle moves the pool of before aside for
the transition comparisons; `StylePool::release()` on each element's old slot as the walk leaves it (`prev_index`) frees the old styles
as the new ones fill, so the peak is about one pool, not two (`SharingStats::peak_styles`).

`StyleEngine::set_style_sharing_enabled()` and `get_sharing_stats()` exist for the tests and the benchmarks.
`HtmlView.get_update_stats()` says where the last update spent its time (stylesheets, style, layout, display list, paint).

Container queries make style depend on layout. After layout, `HtmlView::_update()` asks `StyleEngine::get_query_containers()`
for the elements that are query containers and reports each one's content box with `set_container_size()`. The engine
evaluates `@container` conditions and `cq` units against the last reported size, and when a size change could change an
answer it marks the container's descendants for restyle and returns true: the view then runs `update()` and layout again
(at most `MAX_CONTAINER_QUERY_PASSES` rounds per frame). A rule inside `@container` carries its conditions
(`DeclSet::container_conds`) and `each_match()` checks them per element; `container-type` also gives the box an independent
formatting context and (inline-)size containment (`ComputedStyle::contained_axes()`, read by the block, flex, grid and
intrinsic size code).

Registered custom properties (`@property`) live in `RegisteredProperty` (syntax, inherits, computed initial value) in the
style engine; `style/css_registered.cpp` parses `syntax` strings and computes and interpolates typed values as token lists.
Animated custom properties are injected into the cascade through `ElementAnim::custom_applied`, so every `var()` reader and
inheriting descendant follows them. `CustomPropertyMap` (the map of custom properties a style holds) is a short chain (task 771): `values` is what the
map adds or changes over `parent`, `hidden` the names it unsets, `depth` at most `MAX_DEPTH` (past it the map is a flat copy); read it with `get()`,
`for_each()`, `size()` and `flatten()`, never `values` alone, and `set_canonical()` drops what the parent gives anyway so `equal()` can compare deltas. The
style walk keeps `Impl::customs_subtree`, per element a bloom of what it and the elements below read of custom properties (`uses_customs`, with
`CUSTOMS_ANY` for a declared custom property, a pseudo-element style or an animated one), growing until the next full restyle. A customs-only walk
leaves out a child whose bloom does not meet the changed names (a changed `--shader-*` name meets all of them); the elements below it keep the old
map until the walk reaches them (an element that declares nothing is given its parent's map when visited: `custom_stale_fixed`), and
`get_computed_value_text()` of a `--name` climbs to the nearest element that declares customs. Counters live in `layout/css_counters.{h,cpp}`, driven by the box-tree build in
document order; `ComputedStyle` carries `counter_reset`, `counter_increment`, `counter_set` and `content_items`. A document
with author counters (`LayoutTree::counters_author`) keeps the counters in scope at every element (`LayoutTree::counter_states`,
made by the build when `StyleResult::may_have_counters`): a subtree built again starts from them, and the layout stays in part when what
it leaves for the rest of the page is what it left before, or changed only where nothing after it reads that counter (the states of the
elements after it follow); else it is made in full. A list item numbered outside a list (`counters_exotic`), a page with a top layer
and one past `CounterStates::MAX_INSTANCES` lay out in full; plain lists stay incremental on their own. A child that applies counter
properties of its own (a row with `counter-increment`, a list item) is built alone like any other when the counters are known and none
of them counts down (`CounterStates::reversed`, an `<ol reversed>`: their start value counts the list, which the child is one of;
`FlowCtx::plan_child_rebuild()`), so a size change or a row at the end of a counted list lays out that row, not the list (task 630). On a
page with no author counters a list item whose geometry alone changed keeps its boxes (the same function).

MSDF text: text is drawn from the text server's bitmap glyph atlas at the rendered size, or from multichannel signed
distance field glyphs. Layout always measures with the bitmap fonts, so geometry is identical in every mode; only paint
chooses, per text fragment, in the display list builder (`PaintOp::text_msdf`, `paint/text_rendering.h`).
`HtmlView.text_rendering` (project setting `html_ui/text/rendering`) is Auto, Bitmap or MSDF, and `-godot-text-rendering`
overrides it per element. Auto picks MSDF for text under a transform that scales, rotates or skews, for text whose
`font-size` is animating (`StyleEngine::get_font_size_animating`), and for text at least `msdf_min_size` px on screen.
`FontResolver::resolve_msdf()` gives each face a twin made once (source size 48 px, range 16 px); the painter looks a
glyph's twin up by font RID and draws bitmap when there is none.

Presentational attributes (`style/presentational_hints.{h,cpp}`): each element's legacy attributes (`bgcolor`, `align`,
`valign`, table `border`/`cellpadding`/`cellspacing`/`rules`, `width`/`height`, `<font>`, `<hr>`, list `type`, ...) become
declaration text, parsed once and shared by elements with the same text. They cascade at `ORIGIN_PRESENTATIONAL`, between
the user agent and every author rule (author declaration numbers start at 256). `TextAlign` gains `-webkit-left/-right/
-center` (centres fixed-width block children, as Chrome does for `align=center` and `<center>`).

IME and on-screen keyboards: `HtmlView::_set_text` receives the web virtual keyboard's text (as `LineEdit::_set_text`);
the IME pre-edit is drawn at the caret and committed on blur; the candidate position follows the caret every tick;
`HtmlView::vk_inset` shortens the visible height by `DisplayServer.virtual_keyboard_get_height()` (web: from
`visualViewport`) and scrolls the focused field above it. Test seams `_ime_test_set`, `_ime_test_end`, `_vk_test_set`.

Incremental layout: a change under a box with a fixed pixel width and height is confined to that box, and so is one under an
absolutely positioned box that nothing in the flow reads (`positioned_stands_alone()`; one with `left: auto` and a width from
its content, as a count in a slot's corner, is laid out again from the static position `layout_one_positioned()` recorded in
`Box::abspos_static`). Otherwise the
changed element's parent has its boxes rebuilt and the page is laid out from the initial containing block, with a per-box
cache (`Box` fields in `layout_tree.h`): a box asked for the same result as last time (same available space, containing
block, forced size and style) is translated instead of laid out. Flex and grid lay out all their items as in a full pass;
a box laid out twice by its parent (measure, then place) answers the first call from a summary of the second. Floats,
tables, sticky, split inlines and author counters still lay out the whole page; a box with a positioned descendant whose
containing block is above it is always laid out again. `[HtmlUI][Perf][Incremental]` compares every incremental result
box for box with a full layout (`HTML_UI_INC_SOAK=<n>` for longer random runs).

## Contract headers

These are shared between work packages. Change one only by asking the lead (say what and why in your report); adding a
field you also fill is fine.

- `dom/html_dom.h` (Dom), `css/css_types.h` (tokens, AST, selectors), `style/computed_style.h` (ComputedStyle),
  `style/style_engine.h`, `layout/layout_tree.h`, `paint/display_list.h`.

## Work packages and file ownership

| Package | Owns |
|---|---|
| parse | `thirdparty/lexbor/` (HTML subset only), `lexbor.SCsub`, `dom/*.cpp`, `dom/html_parser.{h,cpp}`, `css/css_parser.cpp`, `css/selectors.cpp` |
| style | `style/*.cpp`, `style/properties.json`, `style/css_properties_gen.py`, `style/ua_stylesheet.css`, `style/*_values*.{h,cpp}` |
| flow | `layout/layout_engine.cpp`, `layout/box_tree.cpp`, `layout/block_layout.cpp`, `layout/inline_layout.cpp`, `layout/positioned_layout.cpp`, `layout/font_resolver.cpp`, `layout/layout_tree.cpp` |
| flexgrid | `layout/flex_layout.cpp`, `layout/grid_layout.cpp` |
| view | `register_types.cpp`, `view/*`, `paint/*`, `doc_classes/*` |
| parity | `tests/` (the Chrome geometry harness, fixtures, runners) |
| editor | `editor/*` (later round) |

## Rules

- Godot conventions (CLAUDE.md at the repo root): `memnew`, `Vector`/`HashMap`/`LocalVector`, `ERR_FAIL_*`, no STL in
  engine code, no exceptions. Namespace `HtmlUI` for internals; exposed classes are Godot classes without a namespace.
- Every new source file gets Godot's licence header: run `python misc/scripts/copyright_headers.py <files>`.
- Build: `/mnt/109313D2109313D2/godot-editors/godotwebgpu-wt/build-editor.sh <your worktree>` (niced, ccache-shared, ~30 s
  when little changed). Never run scons in the main checkout `/mnt/109313D2109313D2/godot-editors/godotwebgpu`.
- Tests: headless GDScript, `bin/godot.linuxbsd.editor.x86_64 --headless --path modules/html_ui/tests/project -s <script>`.
  Run only the tests for what you changed.
- Units are CSS px; 1 CSS px = 1 Control px (the view's own scale handles DPI later).

## Adding a CSS property (task 620)

A longhand is one row of `style/properties.json`. The row names the property and says how the style code treats it; the code that is a
plain mapping is generated from the row (`style/css_properties_gen.py`, run by `SCsub`, written to `style/css_style_*.gen.inc`, which are
not committed), and the rest is a hand-written case that the row points at with `"custom"`. A longhand without every key below fails the
build with a message that names it, so there is no parallel `switch` to forget.

- `fields`: the `ComputedStyle` members the property writes, as C++ expressions (`"position"`, `"inset[0]"`, `"sound[ComputedStyle::SOUND_HOVER]"`).
  `"rare": "<accessor>"` says they are members of one of the style records (`"grid"`: read through `grid()`, written with `set_rare()`).
- `copy`: `css_copy_property()`, what `inherit`, `initial`, `unset` and an animation do. `"plain"` is `to.f = from.f` for every field;
  `"stretch:STRETCH_WIDTH"` is a plain copy of a size that may be `stretch` and the bit that says so; `"custom"` is a case in the switch of
  `css_copy_property()` (a colour that is `currentColor` when copied from the initial style, a property of the bit-packed arrays of a record).
- `diff`: what a change to the fields is for `css_diff_styles()`: `layout`, `geometry` (a layout change that moves a size and nothing the
  boxes are made from; also what `css_property_is_geometry()` says), `paint`, `moved` (a transform's) or `other`. `"custom"` is a line
  or a block in `css_diff_styles()`, which also holds the fields no single property owns (`lang`, `decorations_above`, the overflow
  propagated to the viewport, `custom_properties`).
- `serialize`: `css_serialize_property()`, the computed value as text, from the first field alone: `"length"`, `"number"`, `"px"`,
  `"color"`, `"int"`, `"align"` or `"kw:kw_table"` (a keyword table of `style/css_keyword_tables.h`). `"custom"` is a case in the switch.
- `apply`: `css_apply_longhand()`, reading the value into the first field, when that is all there is to it: `"kw:kw_table"`, `"color"`,
  `"length"`, `"border-width"` or `"lp:LP_FLAGS"` (`css_parse_length_percentage()` with those flags). `"custom"` is a case in one of the
  `css_apply_longhand_groupN()` functions of `style/style_apply.cpp`.
- `access` (optional): the property is a `Length`, a `float` or a `Color` the animation code reads and writes by property
  (`css_length_field()`, `css_float_field()`, `css_color_field()`), through the first field.

The keys are not part of what `style/ua_snapshot.bin` is stamped with (`ua_sources_hash()` leaves them out), so a change to how a property
is copied, compared or written does not make the snapshot stale. The order of the rows is still the property's number: new longhands go
before the ones that must stay last (apply order, see above). `[HtmlUI][PropertyTable]` sets every longhand to a value and checks it is
serialised, copied and seen by `css_diff_styles()`, which catches a `"custom"` row that has no case.

## Layout dump (parity harness format)

`HtmlView._dump_layout()` and `LayoutTree::dump()` return, and the Chrome side of the harness produces, this shape:

```
{ "viewport": [w, h],
  "boxes": [ { "path": "html>body>div:nth-child(2)", "id": "x", "tag": "div",
               "x": 0, "y": 0, "w": 100, "h": 20,          // border box, view/page space (no scroll)
               "text": [[x, y, w, h], ...] } ] }        // text fragments (Chrome: Range.getClientRects per text node)
```

`path` is tag names with `:nth-child(n)` from `html` down; elements only, in tree order; `display: none` elements
omitted. Comparison: each element's border box within 0.5 px.

## Script API (Godot classes, owned by the view package; parity and editor code use exactly these names)

`HtmlView` (Control):
- properties: `document: HtmlDocument`, `stylesheets: Array[CssStyleSheet]`, `user_agent_stylesheet: bool = true`,
  `focus_on_click: bool = true`.
- `load_html_string(html: String, base_path: String = "")`, `add_stylesheet_string(css: String) -> void`,
  `clear_stylesheet_strings()`.
- `get_document_element() -> HtmlElement`, `get_body() -> HtmlElement`, `get_element_by_id(id) -> HtmlElement`,
  `query_selector(selectors) -> HtmlElement` (null when none), `query_selector_all(selectors) -> Array[HtmlElement]`,
  `create_element(tag) -> HtmlElement`.
- `get_computed_style(element: HtmlElement, property: String) -> String` (serialised like getComputedStyle).
- `dump_layout() -> Dictionary` (format below), `update_now()` (runs style + layout synchronously; tests call it).
- signal `html_event(event: HtmlEvent)` emitted for every dispatched event after DOM dispatch, unless stopped.

`HtmlElement` (RefCounted handle; methods fail gracefully with an error when the element was destroyed):
- `is_valid()`, `get_tag_name()`, `get_id()`, `get_attribute(name) -> String`, `set_attribute(name, value)`,
  `remove_attribute(name)`, `has_attribute(name)`, `add_class(c)`, `remove_class(c)`, `toggle_class(c, force = null)`,
  `has_class(c)`, properties `text_content`, `inner_html`, `outer_html` (read-only).
- `set_style(property, value)`, `get_style(property) -> String` (inline style), `get_computed_style(property)`.
  Writing what is already there marks nothing and queues no update (`StyleEngine::set_inline_property()` returns false): the same
  declaration written last and once, text equal to the attribute, a property taken back that was never set. The same holds for
  `text_content` with the text it has and for a range's `value` with the one it has.
- `get_parent()`, `get_children() -> Array[HtmlElement]`, `get_first_child()`, `get_next_sibling()`, ...,
  `append_child(el)`, `insert_before(el, ref)`, `remove()`, `query_selector`, `query_selector_all`, `matches(selector)`,
  `closest(selector)`.
- `add_event_listener(type: String, callback: Callable, capture: bool = false)`, `remove_event_listener(...)`.
- `get_bounding_rect() -> Rect2` (border box, view space), `focus()`, `blur()`, `click()`, `scroll_into_view()`, `is_same(other)`.
- Form controls: properties `value` and `checked`, `get_selection_range()`, `set_selection_range(start, end)`,
  `get_selected_text()`.

`HtmlEvent` (RefCounted): `type`, `target`, `current_target`, `event_phase` (1 capture, 2 at target, 3 bubble),
`bubbles`, `cancelable`, `default_prevented`, `stop_propagation()`, `stop_immediate_propagation()`,
`prevent_default()`, `position` (view space), `button`, `buttons`, `key` (DOM `key` string), `code`, `keycode` (Godot
Key), `shift_key`, `ctrl_key`, `alt_key`, `meta_key`, `delta` (wheel, px), `input_event` (the Godot InputEvent or null).
Event types: click, dblclick, contextmenu, mousedown, mouseup, mousemove, mouseover, mouseout, mouseenter,
mouseleave, pointerdown/up/move, wheel, keydown, keyup, focus, blur, focusin, focusout, input, change, submit,
scroll, transitionend, animationend.

`on:<type>="method_name"` attributes call `method_name(event)` (or `method_name()` when it takes no argument) on the
HtmlView's own script if it has the method, else on its scene owner. Listeners added this way bubble like any other.

`HtmlDocument` (Resource, `.html`): `source: String`; `CssStyleSheet` (Resource, `.css`): `source: String`. Both load
as text, save as text, and emit `changed` on reload, which an HtmlView using them re-applies (hot reload).
`<link rel="stylesheet" href="res://...">` and relative hrefs (against the document's path) load CssStyleSheets;
`<style>` blocks are author sheets in document order.

## Components (view/html_component.{h,cpp})

A component is a `.html` file (template plus `<style>`, optionally `<link rel="stylesheet">`) with an optional script of
the same base name beside it (`.gd`, else `.gdb`), registered under a tag name that contains a hyphen. Light DOM only:
there is no shadow tree.

- Registration: every `<name>.html` under the project setting `html_ui/components/folder` (default `res://components/`,
  searched recursively, read once on first use, `HtmlView.rescan_components()` reads it again) registers `<name>` when the
  name is a valid custom element name. By hand: `HtmlView.register_component(tag, html_path, script_path = "")` and
  `register_component_source(tag, html, script)`, static, process-wide, which win over the folder.
- Expansion: when an element with a registered tag is attached to the document (at load, `append_child`/`insert_before`,
  `inner_html`), its children are detached, the template is cloned inside it, and the children are distributed to the
  template's `<slot>` elements: `<slot>` takes text and children without a `slot` attribute, `<slot name="x">` the children
  with `slot="x"`, the first slot of a name wins, a slot nothing was assigned to keeps its fallback content, and the
  `<slot>` element itself is replaced by what it holds. Children no slot wants are removed. Slotted nodes are the original
  nodes (handles and ids stay valid). A component containing itself is not expanded the second time. Expansion is
  synchronous, so `query_selector` works straight after `append_child`.
- Styles: the template's `<style>` text (and linked sheets) is rewritten once per component and view into one author sheet
  listed before the page's own sheets: every style rule's selectors get `:where(<tag>) ` in front (no added specificity,
  and the page wins ties, as outer rules beat shadow-tree rules), `:host` becomes `:where(<tag>)` and `:host(<compound>)`
  `:where(<tag>):is(<compound>)`. @media/@supports/@container/@layer bodies are rewritten, @keyframes and @font-face are
  copied (their names are global). Slotted content sits inside the host, so a scoped rule can reach it; that is the one
  difference from shadow DOM. `:host-context()` and `::slotted()` are not supported.
- Script: one instance per host, created when the element expands (`ClassDB::instantiate` of the script's base type,
  which must be RefCounted or HtmlComponent; scripts only run when scripting is enabled, so in the editor only `@tool`
  ones). The engine calls, when defined: `_ready(host)` once everything is in place, innermost component first;
  `_attribute_changed(name, old, new)` for `HtmlElement.set_attribute`/`remove_attribute` on the host after `_ready`;
  `_removed()` when the host is removed or the document replaced. `HtmlElement.get_component()` returns the instance.
- `on:click="method"` on a node cloned from a template resolves on that component's script first, then as before on the
  view's script and scene owner. Slotted nodes belong to the page, not the component.
- Hooks outside the new files (all tagged `// components`): `HtmlView` has a `ViewComponents components` member, calls
  `clear()` at the start of `load_html_string` and in the destructor, `expand_all()` at its end, `subtree_removed()` from
  `notify_subtree_removed()`, `find_handler_object()` in `_get_on_handler()` and lists the scoped sheets first in
  `_rebuild_sheet_entries()`; `HtmlElement::set_attribute`/`remove_attribute`/`insert_before`/`set_inner_html` call
  `attribute_changed()`/`expand_subtree()`; `register_types.cpp` registers `HtmlComponent` and the project setting.

## Data binding (`view/html_binding.{h,cpp}`)

`ViewBindings` ties `bind:<kind>` attributes (`text`, `attr.<name>`, `class[.<name>]`, `style.<prop>[.<unit>]`, `show`,
`if`, `for`+`key`, `value`, `checked`) to a model (`HtmlView.model`, `HtmlElement.model`, or a component's script). An
expression is a Godot `Expression` parsed once; a plain path (`a.b[3].c`) is walked directly. Dependencies come from the
expression text (path steps, `*` for a list row's live index; a method call on a path depends on its subtree; a bare call or
`self` on everything), so `notify_changed(path)` dirties only bindings reading that path, above or below it. Objects met
while reading are watched through `changed`/`property_changed`; `bind_poll` dirties everything each frame. Dirty bindings
run in `flush()` at the top of `HtmlView::_update`, before style, in three phases (for/if, then text/attr/class/style/show,
then value/checked), and write the DOM only when the result changed. Lists diff by key with a longest-increasing-subsequence
pass, so moved rows keep identity, focus, form state and running transitions; template content is taken out of the
document. A hidden `bind:if` element is detached behind a comment placeholder with its bindings suspended. Hooks elsewhere
are tagged `// binding`. Tests: `[HtmlUI][Binding]`.

Self-notifying models (task 654, `view/html_model.{h,cpp}`, `GDScriptParser::make_observable`). `HtmlModel` (a RefCounted) has
`notify_changed(name)`, which emits `property_changed(name)`. `@observable` (a variable, or the script or inner class, before `extends`) makes
the GDScript parser build an inline setter for each plain member variable, as if the author had written
`set(v): name = v; notify_changed(&"name")` (the AST is made by hand in `make_observable`, so `.gd` and `.gdb` share it; it is not made for static
variables, ones with their own getter or setter, or `_`-names, and an explicit `@observable` on one of those is an error). `ViewBindings` watches an
Object by its `changed` and `property_changed` signals as before, but `Observed` now files each watching binding by the member it reads of that
object (`by_member`), which `_resolve_chain` knows (the next segment of the path); `bound_property_changed(name, oid)` marks `by_member[name]`
and `any`. A binding is in `any` (so every announcement marks it) when it reads the object whole, calls a method on it (`Program::wide`), or reads
a member with no `@<name>_setter` (`member_announces_by_name`: a getter's derived value may read any member; a plain variable the script
announces by hand is as before). A `property_changed` whose first argument is not a name marks everything, as `changed` does. Counts: 500
bindings, 2 reading `gold`: one write is 2 evaluations (500 for a model that only emits `property_changed` from a plain variable, as before).
The debug-build detector (`ViewBindings::_sample_unnotified`, `DEBUG_ENABLED`): `tick()` evaluates up to 8 bindings per frame (round-robin, not
dirty, not two-way, not in poll mode) with observation off and compares `Variant::hash()` of the value with the one its last evaluation made
(`Binding::sample_hash`); a difference is `_report`ed once, naming the first dependency paths (`items[3].count`, the row's live index in place of
the `*`). It is not in `Stats::evaluations`. `html_ui/debug/warn_unnotified_changes` turns it off. Tests: `[HtmlUI][SelfNotify]`.

Cost of a list (task 724): the dependencies of a binding in a row that read the row's own item (`r.name`, `index`) are filed under
the row's scope (`Scope::row_bindings`), not in `by_root`, so a change to `rows[5].name` looks at the six bindings of row 5, not every
binding of every row; `lists_by_root` finds the `for` bindings whose list a path runs through. Bindings of the same expression text share
one parsed `Expression` (`_parse_shared`). `_apply_for` claims rows from both ends by key first, hashes only the middle, and clones a row
with `Dom::clone_subtree()`. `notify_list_changed(path)` marks a path as a membership change: what reads the list as a whole runs, the
rows' own bindings do not. `ViewBindings::test_old_lists` brings the old way back in the same binary (counters in the
`[HtmlUI][Binding][Perf][Counts][Lists]` tests).

Paint order note: a positioned box with `z-index: auto` is painted as a unit, but its positioned descendants belong to the
nearest enclosing stacking context's lists, not to the box (`_collect_rec` recurses through it). The painter's root canvas
item has draw index -1, so every hosted child Control draws above the page whatever its index. Slots are repositioned on
`NOTIFICATION_CHILD_ORDER_CHANGED` and child renames without a layout. Toggling `transform` between none and a value is a
layout change (it makes a containing block); a change between two transforms is paint-only.

Game-art CSS (task 190): `PaintOp::nearest` (image-rendering crisp-edges/pixelated) cuts a painter RUN, so each run has one
texture filter. `PAINT_STYLEBOX` draws `-godot-stylebox` between background and border/content (`DisplayList::styleboxes`).
A `PAINT_PUSH_LAYER` with `resource_index >= 0` is a `-godot-material` layer (`DisplayList::materials`, `MaterialSpec`): the
element and its descendants are drawn into a canvas group, and the material runs over `shape.rect` (border box plus
`-godot-material-margin`). The painter keys the layer on material and shader, not on its params (`Spec::extra` carries their
hash into the content), so a uniform change is a `material_set_param`, not a re-record. border-image is drawn as own quads
(CSS centres repeated tiles; `canvas_item_add_nine_patch` cannot), scaled pieces from cached region textures so neighbours
never bleed. `TextFragment::clamped` marks lines past a line clamp. `StyleEngine::has_active_animations()` keeps the view
ticking while a transition runs. Pixel harness against Chrome: `tests/pixel/` (README there).

## Screens and input (task 194)

`HtmlScreenStack` (`view/html_screens.{h,cpp}`) is a Control whose screens are separate `HtmlView`s (an HtmlView, an
HtmlDocument, a `.html` path or a component tag), so each keeps its own DOM, focus, scroll and transitions and overlays
compose with Godot's draw order. The root element carries `data-state` and a matching class (`-godot-screen-entering`,
`-active`, `-inactive`, `-leaving`); a popped screen stays until its transition ends. Screens below the top are inert
(`HtmlView.inert`) and remember their focus; actions route top-down through the active screens, and back goes to
`request_cancel()` (closes a modal dialog, else a cancelable `cancel`, else pop).
Focus scopes: inert is the `inert` attribute plus `STATE_INERT` on the roots a modal `<dialog>` or a covered screen leaves out;
hit testing inert content swallows the event. `-godot-focus-wrap` and `-godot-focus-group` live in `HtmlView::_spatial_impl`
(`view/html_view_scopes.cpp`). Device state is process-wide in `HtmlInputDevice`, mirrored as `STATE_DEVICE_*` on the
document element (`:-godot-device()`). `<godot-input>` prompts are rebuilt in `_update`, scanned only once the DOM has made
one (`Dom::input_prompt_seen`); glyph textures register under `godot-glyph://` urls. Modal dialogs, popovers and the
form pickers use the top layer (see "Top layer, popovers and anchor positioning").

## Drag and drop, pointers and gestures (task 196)

`ElementState` and `Node::state` are `uint32_t` (194 uses bits 9-14, 196 bits 15-17: `STATE_DRAGGING`, `STATE_DROP_TARGET`,
`STATE_DRAG_IMAGE`). `HtmlUI::DragDrop` (`view/html_view_drag.cpp`) and `HtmlUI::Pointers` (`view/html_view_pointer.cpp`,
`view/html_view_gestures.cpp`), declared in `view/html_view_interaction.h`, are friends of `HtmlView` called from fixed hook
points in `html_view_input.cpp`. A target accepts a drop only by cancelling `dragover`; `:-godot-drop-target` marks the
element whose listener cancelled it. The ghost is the source's part of the display list (ops selected by geometry inside
its border box, since box ops carry no box id), captured with `:-godot-drag-image` set and drawn by a second
`CanvasPainter` in a top-level Control. A drag leaving the view is handed to the Viewport (`force_drag`) with the
`HtmlDataTransfer` as its data; a Control's drag arrives through `can_drop_data`/`drop_data`. Mouse is pointer 1, a touch
`2 + index`; mouse events emulated from touch fire no pointer events. Without emulate_mouse_from_touch a tap makes them itself
(`Pointers::_tap_as_mouse`: an emulated press and release through `_mouse_button`), so a tap clicks either way. `touch-action` is intersected up the ancestors and
touch scrolling waits for `html_ui/gestures/touch_slop`. Gesture time comes from `Pointers::now()`
(`HtmlView::_process_frame_for_test(msec)` switches to a test clock).

## Localisation and bidi (tasks 192, 213)

The `Dom` carries a `TextLocalizer*` (`view/html_localization.{h,cpp}`); the DOM keeps the source text, and layout and form
controls read `get_display_text()` / `get_display_attribute()` for anything shown, never `Node::text` or the attribute
directly. Gating follows Control's `can_auto_translate()`; `translate`, `data-tr`, `data-tr-context`, `data-tr-plural` and
`data-tr-n` are attributes (translation happens before style). Text and attributes written by bindings are not translated
unless `translate="yes"`. `ComputedStyle` has `lang` (inherited; an element with its own `lang` is not shared) and
`unicode_bidi`; logical longhands have no storage and map through `css_logical_to_physical()` with `StyleContext::rtl`, so
they must stay the last longhands in `properties.json` (apply order is id order; `direction` applies first). Inline boxes
insert bidi controls as zero-width `ITEM_BIDI` items so the TextServer's UBA isolates them, and the inline formatting context
reorders pieces visually (`reorder_pieces`) for any paragraph with RTL text or controls. Font fallback order: page
families, theme font, per-language list, general list, then (editor builds) the engine's Noto faces.

## Accessibility (task 193)

`view/html_accessibility.{h,cpp}` builds a plain model (`A11yTree`/`A11yNode`) from DOM, style, layout and form state:
HTML-AAM/ARIA roles, accname 1.2 names, states, relations, live regions. `A11ySink` hands it to the server
(`view/html_view_accessibility.cpp`): `sync_structure()` creates, frees and reorders server elements outside the update
notification, and `push_pending()` resends only nodes whose signature changed. The model is rebuilt only while a screen reader
is active, when DOM version, layout, scroll or focus changed, at most every 100 ms unless focus moved. `HtmlView::_frame`
calls `_a11y_frame()`; `_update` and `_scroll_box_by` mark it dirty. Roles and flags the server lacked were appended to
`AccessibilityServerEnums` and the AccessKit driver's map (additive). `MediaEnvironment` carries `prefers_contrast`,
`forced_colors`, `prefers_reduced_transparency`, `text_scale` and `min_font_size`; `StyleContext::text_scale` scales absolute
sizes and `css_apply_forced_colors()` (`style/forced_colors.cpp`) runs at the end of `compute_style`. The colour-vision
filter is an internal ColorRect with a screen-texture shader that `_position_slots` skips. The audit's gamepad-reach check
copies `navigate_spatial`'s scoring (`view/html_accessibility_audit.cpp`): keep them in step.

## Performance at scale (task 199)

The painter's layer key is only "group opacity or not"; a layer's transform and exact opacity (`Spec::params`) are applied to
its canvas item in place, so scrolling or animating a layer records nothing again (`-godot-material` layers keep the full
key). `content-visibility: hidden`, and `auto` more than 1.5 viewports from what is visible, skip the layout and paint of
their contents (task 324, below). HtmlView caches the display server's environment
(scale, dark mode, reduced motion, contrast, touch) for 1 s; `NOTIFICATION_ENTER_TREE` invalidates it.
`HtmlView.get_paint_stats()` reports the painter's item counts. The Control-vs-HtmlView suite is
`tests/bench_vs_control/` (`run.sh`, `--check` against `baseline.json`): run it on every later HTML UI merge that can move
performance.

## Form controls drawn from parts (task 187)

Every form control is drawn from internal elements (`Node::internal`, `Dom::create_internal`): children after the control's
own, tagged `-godot-pe-<name>`, invisible to script (children, innerHTML, textContent, `*`, structural selectors and event
targets skip or retarget them) and matched only by selectors that name them: `::-webkit-x` and `::-godot-x` are rewritten at
selector-parse time into a descendant type selector. The native look is UA rules carrying `:-godot-native` (-auto, -base),
which the cascade drops for `appearance: none` on the control and its parts. Pickers (select, date, time, colour) and the
validation bubble are `position: fixed` parts placed after layout (`FormControls::place_popup`), not Godot popups and not
yet the top layer (task 215). `Node::state` / `ElementState` are 32 bits (187's states are bits 18-24). The pointer hit test
follows scrolled boxes and the document scroll. `Box::border_edge_baseline` gives checkbox, radio and range Blink's
border-box-bottom baseline. Constraint validation and `pattern` use a small JS-regex engine in the module.

## Tooling (task 200)

`style/css_lint.{h,cpp}` reports what the cascade ignores (`css_lint_sheet`, `css_lint_declaration_text`; same
`css_declaration_is_valid()` as the cascade). `paint/paint_debug.{h,cpp}` computes the overdraw map (4 px cells, clips and
layer transforms honoured); `CanvasPainter::set_track_repaints()` + `Stats::repainted` feed paint flashing.
`view/html_view_tooling.cpp` holds HtmlView's tooling API (`get_update_stats`, `get_css_warnings`, `set_debug_draw`,
`highlight_element`, `get_element_at_point`, source locations, `edit_sheet_declaration`). `view/html_inspector.{h,cpp}` answers the
`html_ui` debugger capture's messages (listed in its header); `view/html_debugger.{h,cpp}` registers it, under
`DEBUG_ENABLED` only. Editor side: `editor/html_ui_debugger` (debugger tab), `editor/html_ui_tools` + `visual_edit`
(move/resize with snapping, written back as CSS through the patchers), `editor/keyframes_source` (keyframe text patches).
Debug modes cost nothing when off. Overdraw and flash rects ignore ancestor CSS transforms outside the display list's layers.

## Test automation, limits and sandbox (task 201)

`HtmlUITester` (`view/html_ui_tester.{h,cpp}`) drives a view like a player on a clock it owns (`HtmlView._set_manual_clock`,
`get_element_at_point`; the caret does not blink when deterministic) and compares golden pictures. `dom/html_limits.{h,cpp}`
holds `Limits` (project settings `html_ui/limits/*`, `html_ui/security/*`, also HtmlView properties), `ResourceGate` (every
file a page names, `url()`, `<img>`, `<link>`, `@import`, `@font-face`, passes it before any cache; default roots `res://`
and `user://`, sandboxed pages set their own and lose `-godot-stylebox`/`-godot-material`) and `UpdateBudget`, polled by
style, layout, inline layout and paint: a stage that sees it exceeded returns early and the view suspends the update,
keeping the last frame, until something changes. New loops over the page must poll it. Fixed caps: CSS blocks 32 deep,
selector match 50000 steps, font-size 16384 px, lengths 2^25 px, numbers clamped to float range (`Length::resolve` maps NaN
to 0). `Dom::set_limits`, `is_full()`: code that creates nodes from outside content asks `is_full()` first. Fixed limits that are not
settings (task 613; each warns once, tests in `test_html_ui_limits.h`): 10000 grid tracks per list and grid lines clamped to +-10000
(`css_grid_values.cpp`; the occupancy table in `grid_layout.cpp` stops at 16M cells), 1000 table columns (`table_layout.cpp`), 32
nested parentheses in a media, container or supports condition (`style_media.cpp`), 256 chained custom properties and 65536 tokens in a
substituted value (`css_values.h`), 256 sheets loaded by `@import` (`html_view_limits.cpp`), `bind:for` reads `max_dom_nodes` items,
An+B numbers clamped to +-INT32_MAX and matched in 64 bits (`selectors.cpp`). Fuzzing:
`tests/fuzz/` (`html_ui_fuzz=yes`, four libFuzzer targets; `corpus/regression` replays in `[HtmlUI][Fuzz]`). Experimental
API is marked `experimental=""` in the class reference. The deprecation policy (experimental may change with no alias;
everything else keeps a deprecated alias that warns until 2.0, `view/html_deprecation.{h,cpp}`) is in the wiki
(HTML-CSS-UI-Deprecation-Policy) and the docs site (`tutorials/ui/html_ui/migrating.rst`). Times in script and in project
settings are milliseconds.

**Recording (task 664).** `HtmlUIRecorder` (`view/html_ui_recorder.{h,cpp}`, in the build only with `html_ui_tester`) writes a play session as an
`HtmlUITester` script. It listens through `HtmlView::input_tap`, a function pointer that `HtmlView::gui_input()` (after the inert test) and
`HtmlScreenStack::input()` call first with the node and the event; null, so one test per event, while nothing records. A view that is a screen of
a stack records the stack. Events become steps: a mouse press is held until its release (a click, a double click by upgrading the click before it,
a drag when the pointer moved 8 px and ended over another element, a wheel turn merged with the turns before it within 700 ms), characters typed into a
focused text field are one `type_text`, other keys `press_key`, and a pad button or an `InputEventAction` the first `ui_*` action
`HtmlInputDevice::actions_for_event()` gives. The same event reaching the stack and then a screen is told apart by event id and source. Elements are named
by `HtmlUIRecorder::selector_for()`: `#id` or `[data-test]` (unique, and not with a run of four digits), the accessibility tree's role and name as a
`{role, name}` Dictionary (`HtmlUITester::_find_by_role()`), tag and class, then a path (marked fragile). `target_node()` climbs from the element under the
pointer to the nearest button, link, field, role or test-attribute element within five levels. A wait step comes first when the target was not in the set of
visible elements taken when the step before began (`_snapshot()`), `:not(:disabled)` when it was disabled in it, and `wait_for_screen` when the top screen
of a stack changed between steps. `HtmlUITester::create_for_stack()` follows the top screen (`_sync_stack()`) and `press_action()` feeds the stack
`InputEventAction`s so a recording of it is also recorded. The editor's HTML UI debugger tab starts and stops it with the `record_start` and `record_stop`
messages (`view/html_debugger.cpp`); the reply `recorded [script, steps, name, warnings]` is written to `res://tests/recordings/`. Tests:
`tests/test_html_ui_recorder.h` (`[HtmlUI][Recorder]`).

**Model history (task 664).** `ModelHistory` (`view/html_model_history.{h,cpp}`) is made by `ViewBindings::get_history(true)` and read through
`HtmlView.get_model_history()`. While it is on, `notify_changed`, `notify_list_changed`, `object_changed` and `object_property_changed` begin an entry (the
model's members are copied, the difference from the last known state is the entry's `changes`), `_mark()` credits each binding it marks to the entry, `_process()`
and `_process_interpolation()` file a `Run` (kind, element, expression, `file:line`, value before and after, whether the DOM was written) with the entry that
marked it, and `flush()` closes the open entries and ends the writes of a step. A step (`step_to()`) sets `restoring` first, so the model's own setters and the
bindings it marks add no entries, writes the members that differ back, then announces everything. Off, the cost is a pointer test in `_mark()`,
the four notifiers and `_process()`. The DevTools `ModelHistory` domain (`editor/cdp/cdp_model_history.{h,cpp}`: `enable`, `disable`, `getEntries`,
`getState`, `stepBack`, `stepForward`, `stepTo`, `clear`) is one registration line in `CdpServer::_build_methods()`, so a game's pages have it too.
Not done: a model set on an element of its own, an `Object` member's own fields, and an event pushed to the client when an entry is made (it polls with `since`).
Tests: `tests/test_html_ui_model_history.h` (`[HtmlUI][ModelHistory]`).

The sandbox (tasks 611, 612 and 668) has two gates, each with an allow list the game owns, and `sandbox` itself is false by default
(a test asserts it). Files: a sandboxed view asks `ResourceGate::allows_file_kind(kind, path)` as well
as `allows_path()` (the extension list `Limits::sandbox_file_types`, default `Limits::default_sandbox_file_types()`, one list for
every kind, `HtmlView.sandbox_file_types`, the project setting `html_ui/security/sandbox_file_types`; never a `uid://`; the kind only
words the message), and every loader then reads the file as bytes and decodes
it itself (`ImageDecode::load_plain`, `FontDisplay` with `plain`, `HtmlView::_load_sheet_file`, `load_plain_sound`, a
`VideoStreamTheora` made with `set_file`, an `<iframe>`'s text) and never calls `ResourceLoader`: a new loader for a page-named
file must do the same when `gate.is_sandboxed()`. Calls: every expression runs with `Expression::set_call_filter()`
(`binding_call_filter` in `view/html_binding.cpp`), every on:* handler passes `HtmlView::sandbox_allows_call()` in
`_call_on_handler` before `callp`, and `ViewBindings::_get_global_for()` refuses autoloads and singletons, so there is no path
that names a method without being checked. The allow list for calls is `Limits::sandbox_allowed_calls` (`HtmlView.sandbox_allowed_calls`,
the project setting `html_ui/security/sandbox_allowed_calls`, empty by default): entries `Name` or `Name.method` of an autoload or
engine singleton. `HtmlView::_sandbox_call_listed()` (inside `sandbox_allows_call()`) compares the receiver with the object
`ViewBindings::get_global(Name)` finds now, so a node of the same name, or an object a listed method returns, is not listed;
`_get_global_for()` lets a page name a listed global (`sandbox_lists_global()`). Callable and Signal arguments are refused before the
list is asked. An `<iframe sandbox>` in a page that is not sandboxed drops the call list (the frame's content is not the game's mod).
A new path that names a method or a global must go through both, and a new loader through `allows_file_kind()`. What is refused is told once with `HtmlView::sandbox_blocked()` (the console).

## Filters and blending (task 179)

`DisplayList::filters` (`FilterSpec`) and `viewports` (`ViewportSpec`). A filter layer is a `PAINT_PUSH_LAYER` with
`filter_index`: a canvas group whose own draw runs one shader (`paint/filter_effects.cpp`), keyed on all of the spec but
`FilterSpec::hash`, which is updated in place. `PAINT_BACKDROP_FILTER` makes a `BACKDROP` leaf (a copy-to-back-buffer item and
a draw item). A blending or isolated element is a `VIEWPORT` node: its children render into an offscreen viewport composited
by a Compositing-1 blend shader; the nearest stacking context above a blender is isolated automatically.
`ComputedStyle::makes_containing_block()` covers transform, filter and backdrop-filter. `PaintOp::ancestor_alpha` gives
inherited opacity back to filter, material and viewport layers. Engine facts (TASKS.md traps): canvas groups do not nest;
the back-buffer copy forces alpha 1 and uses the item-local rect; the engine blurs each back-buffer mip level (variance per
level and rendering method is tabled in `canvas_painter.cpp`); a plain `opacity < 1` layer is a modulate, not a group.

## UI sounds (task 197)

`ComputedStyle::sound[SOUND_EVENT_COUNT]` (a url is told apart by "://"), `sound_volume`, `sound_pitch_min/max`, all
inherited. `view/html_view_sound.cpp`: `_ui_sound(event, node)` reads the style and picks the pitch; `_ui_sound_request`
applies the theme's per-sound interval, emits `ui_sound_requested`, then plays through a pool of `AudioStreamPlayer` children
(so web playback goes through the Sample driver) with the polyphony cap. `_sound_target`/`_sound_hover` own the pointer rules.
Anything new that opens or closes calls `_ui_sound(SOUND_OPEN/CLOSE, node)`; focus moves made by an open or close are wrapped in
`ui_sound.quiet_focus`.

## Selectors, cascade and view transitions (tasks 182, 183)

A `Selector` keeps its simple selectors flat (task 775): `Selector::compounds` is a `CompoundArray`, one `Vector<SimpleSelector>` (`parts`) where a
compound is a run, the first simple selector of the run carrying the combinator to the compound before it and the length of the run, the others how far
back the run starts. `compounds[i]`, `compounds.back()` and range-for hand out `CompoundSelector` values (a combinator and a span of the array: not stored,
not to be kept; keep the array or `&simple[0]`). The matcher and the `:has()` walk name a compound by the index of its first simple selector
(`at_start()`, `prev_start()`, `next_start()`, `subject_start()`). The parser builds `CompoundBuild`s on a per thread stack and `assign()` moves them into
the one exactly sized block; a compound of more than 32,767 simple selectors is an invalid selector. The snapshot bytes are as they were.

A `SimpleSelector` is 24 bytes (task 783): the small fields (type, operator, pseudo, combinator, run position, `has_extra`), `name`, and one slot that is
either a `String` (an attribute's value, the text of `:lang()`, `:dir()`, `:-godot-device()`) or a counted reference to a `SelectorExtra` (the An+B of
`:nth-*()` and the `SelectorList` of `:not()`, `:is()`, `:where()`, `:has()` and `nth-child(of S)`), told apart by `has_extra`. Read them through
`value()`, `nth_a()`, `nth_b()` and `argument()`; the parser and the snapshot loader write them with `set_value()`, `set_extra()` and `set_nth()`
(on a simple selector no one else holds yet: an extra is shared by copies and never changed after the parse). A selector with neither has no second
block. The snapshot bytes are as they were.

`:has()`: a relative `SelectorList` (`compounds[0].combinator` relates the first compound to the anchor), matched forward by
`_has_match_from`, a leaf of the style-sharing fingerprint, and spending the selector matcher's 50000-step budget. Invalidation is
`StyleEngine::Impl::has_entries`: each `HasEntry` lists per compound the classes, ids, attributes and state bits it reads; a change
at E walks backwards through the relative selector's combinators to the possible anchors (`apply_has_invalidation`). Insertions
and removals arrive as `INVALIDATE_TREE`, logged by `Dom` only while `set_track_tree_changes(true)` (set when a `:has()` exists).
`wide` compounds (`:is(.a .b)`, `:nth-child(of S)`, `:lang()`, `:inert`) mark all ancestors, earlier siblings and descendants.

Rank: `declaration_rank` packs tier (3 bits), inline (1), layer (8; 255 unlayered, 1-254 layers in order, 0 presentational
hints, inverted for `!important`), specificity (8+8+8), scope proximity (8), source order (20). Layers are a `LayerNode` tree
flattened by `compute_layer_ranks()` (sub-layers, then the layer's own rules). `HtmlView::_add_sheet_entry` is the only
`@import` resolver (limits, gate, `layer()`); `declare_layers` keeps `@layer a, b;` stated before the first import.

`@scope`: rules parse as nested in `:where(:scope)`; `DeclSet::scope_conds` lists enclosing scopes and `scoped_match` finds the
nearest matching root with no limit between; the distance is the proximity bits. `@starting-style`: `DeclSet::starting` rules
are matched only for an element's first style or after `display: none`, and handed to `anim_style_changed` as the before-change
style; `display` interpolates per CSS Transitions 2.

`::first-letter` is cut in `box_tree.cpp` after fix-ups (`apply_first_letter`, inline or float wrapper over `Box::raw_begin/end`).
`::first-line` is laid out in `FlowCtx::layout_inline` (`InlineRun::rebuild_for_first_line`): `build_first_line_plan`, build the paragraph with first-line styles, find the
first line's end, rebuild with `Ifc::fl_limit` (items split, `metrics_fl` for line 1, `TextFragment::style` to paint).

View transitions (`view/html_view_transition.{h,cpp}`): `ViewTransitions::start` updates, captures each named element's part of
the display list (nearest named owner) into canvas items through its own `CanvasPainter` (keeping the layout's `fonts_in_use`
alive), runs the callback, captures the new state, and builds real DOM pseudo-elements (`godot-view-transition`, `godot-vt-*`,
`data-vt-name`) that `::view-transition-*` selectors map to. UA rules and one `@keyframes` per group are a user-agent-origin sheet,
written again by each transition and handed over by `_install_sheet()` through `StyleEngine::set_sheets_adding_unmatched()`: the rule index is made again but no
element is restyled and no sheet of the page collected (a transition used to set `sheets_dirty` twice, which restyled the whole page and collected every sheet each time). Its entry stays in
the view's list after the transition: the rules match only the transition's own elements. A live new snapshot (`_refresh_new`) is brought up to date in place
(`_update_snapshot`: the painter's `replay` finds what changed; the viewport draws again only when it did), not freed and made again.
While running the page paints into a hidden holder (`paint_parent`); `_sync_visuals` places the snapshots each frame; the
transition ends when `StyleEngine::node_has_running_animation` is false for every pseudo-element, or on skip.

## Scrolling (task 184)

`HtmlView` owns a `ScrollController` (`view/html_view_scroll.cpp`) and a `ViewScrollbars` (the layout's `ScrollbarProvider` and
paint's `ScrollbarSource`). Every smooth, snapped or scripted scroll goes through `ScrollController::scroll_to`; snap candidates
are collected per axis down to a nested scroll container; a container that scrolled is owed a snap, then `scrollsnapchange` and
`scrollend` once idle 0.1 s or its animation ends (frame `dt` clock: tests use `_process_frame_for_test`). It also owns bar drag,
track repeat and trackpad momentum. `Box::scrollbar` folds into `Box::padding` in `resolve_edges()`, so a specified content-box
size includes the bar; `Box::scrollport_rect()` (padding box less bars) is what scrolls and clips; `LayoutEngine::settle_scrollbars()`
reserves bars for `overflow: auto` (`auto_bars`, `INVALID_NODE` = the document) and `layout()` repeats up to 3 passes, each polling
`UpdateBudget`. Scrollbar parts are styled on demand by `StyleEngine::compute_part_style`, cached by `get_style_serial()`.
Scroll and view timelines: `TimelineProvider` on the style engine, `ViewTimelines` in the view; `timelines_dirty` re-applies them
after a scroll or layout, so they never keep `animate()` running. Parity: `sb_*` fixtures run Chrome without `--hide-scrollbars`
and the Godot dump with classic bars.

## Top layer, popovers and anchor positioning (tasks 215, 195)

`Dom::top_layer_add/remove/get_top_layer` keep the ordered top layer (`STATE_TOP_LAYER`, `STATE_POPOVER_OPEN`; elements leaving the
document are pruned). A top-layer box is absolutely positioned against the viewport whatever its ancestors clip or transform,
adds nothing to their scroll overflow, and is painted and hit-tested last, in order (`LayoutTree::top_layer`, `Box::top_layer`).
`::backdrop` is a real pseudo-element (`PSEUDO_ELEMENT_BACKDROP`); a hit on it targets its element. Modal dialogs, select/date/
colour pickers, the validation bubble and the virtual cursor use the layer. Layout is not incremental while the layer is
non-empty or anchored boxes exist. The Popover API is `view/html_view_popover.cpp` (auto/hint/manual stacks, light dismiss on
press and release, `beforetoggle` synchronous, `toggle` at the next update, focus into and back with `ui_sound.quiet_focus`).
Anchor positioning: `layout/anchor_layout.{h,cpp}` lays out boxes that name an anchor after everything else (`LayoutTree::
anchored`, `anchor_index`; `AnchorSession` resolves `anchor()`/`anchor-size()` for `CalcNode`), tries `@position-try` and flip
fallbacks (`StyleResult::position_try_rules`), and `LayoutEngine::reposition_anchored` re-places them from saved static positions
at the start of `apply_sticky_offsets`, so anchors follow scroll containers. `Dom::get_implicit_anchor` is the popover invoker.
`style/css_anchor_values.cpp` parses the values. The root's own `overflow` never clips the page in the display list (it belongs to
the viewport).

## Media, SVG and environment (task 188)

`layout/media_provider.h` (`MediaProvider`: texture, size and poster for canvas and video) is filled by `view/html_media.{h,cpp}`
(`MediaHost`: canvas textures/SubViewports/Images, a `VideoStreamPlayer` per `<video>` kept as an internal child, a nested
`HtmlView` per `<iframe>` capped by `max_iframe_depth`). `paint/svg_raster.{h,cpp}`: SVG info, root rewrite, an LRU raster cache
keyed on (source, size, view box) bounded by `max_svg_cache_bytes` and shared by all views, the file loader and the inline
serialiser (inline `<svg>` is written back out with the cascade's `fill`/`stroke`/`stroke-width`/`color` and rasterised by ThorVG
at box size times the device scale; the text and its hash are kept per element in `PaintCache::svg_texts` until the DOM's content changes or a node at or under the svg is on the dirty list, and not at all for an svg that pulled in something from elsewhere in the document: an unchanged icon is one look-up, task 719). `DisplayList::textures` keeps rasters alive while drawn. `DisplayListContext` gained
`styles`, `media`, `raster_scale`; `MediaEnvironment.env_vars`, `StyleContext.device_pixel_ratio`, `VarLookup.env_vars`,
`BackgroundLayer.image_resolution` are new. `HtmlView.device_pixel_ratio` is the raster scale (display or window/canvas scale,
whichever is larger; `set_raster_scale()` overrides). @font-face `unicode-range` faces of one family/weight/style form a composite
face and inline layout splits runs where the face changes. Internal children (media, iframes) are skipped by the slot loops
(`get_child_count(false)`). Every new load goes through the ResourceGate.

## Multi-column, subgrid and masonry (task 185)

A multicol container (`ComputedStyle::is_multicol()`) lays its content out in `layout/multicol_layout.cpp` inside `layout_block()`:
each run of children as one tall flow at the column width, then cut into columns; balancing grows the height by the smallest
step that changes any column, as Chrome does. Inside it the layout cache is off, so a change in a column re-lays the container,
and a box inside a multicol is never an incremental region root. A block cut over columns keeps `Box::block_fragments`
(`border_rect` is the union); a container's rules are `Box::column_rules`; painting and hit testing go per piece. Flex, grid
and table containers are cut by bands (task 234, below); nested multicol and scroll containers move whole. A subgrid gets its tracks from the parent through
`SubgridImport` in `grid_layout.cpp`, valid only while the parent lays it out; the parent sizes the axis with the subgrid's items
as extra items. Masonry is `GridLayout::run_masonry()` (`grid-template-rows: masonry`; Chrome 159 only has the flagged
`display: grid-lanes`, which matched on two pages).

When a view transition ends (its animations finish, or `skip_transition()`), `ViewTransitions::_end` frees the hidden holder and
the page's canvas items and then updates the view synchronously, so the page is drawn into the view's own item in that same
frame (task 231: before, the ending frame showed nothing but the clear colour). `start()` passes no repaint, because it updates
straight after anyway, and neither does `clear()`, because it runs while the view or document is going away.

## 3D transforms (task 181)

`ComputedStyle` gained `translate_property`, `rotate_property`, `scale_property`, `perspective`, `perspective_origin`,
`transform_style_preserve_3d`, `backface_hidden`, `transform_origin_z`, and `has_transform()`, `has_transform_family()`,
`used_preserve_3d()`; `makes_containing_block()` also covers translate/rotate/scale, perspective and preserve-3d. `TransformFunction`
gained `ROTATE3D`, `PERSPECTIVE`, `MATRIX3D` and `BLEND` (an unpaired list mixed as decomposed matrices at paint time, so percentages
resolve against the box), plus `z`, `axis` and a 4x4 `matrix`. `style/transform_matrix.*` (`Matrix4`, `css_element_matrix()`,
`css_perspective_matrix()`, `css_interpolate_matrices()`); `html_ui_build_transform()` is now the 2D part of `css_element_matrix()`.
`layout/transform_context.*` decides which boxes are planes of a 3D rendering context, their matrices and their back-to-front order
by centre depth (no plane splitting); painting and hit testing both use it. A plane that stays on z=0 keeps the 2D layer path; any
other is a `PAINT_PUSH_LAYER` with a `ViewportSpec` that is `projected` (`matrix` column-major, layout coordinates to the layer's
parent, `resolution` rounded up to quarters, at most 2x), drawn by `paint/projection_layer.*` as the exact inverse homography per
pixel over the clipped quad. Unlike a blend layer it copies nothing, so it may sit inside canvas groups; an empty plane is removed.
Hit testing goes through the inverse projection, nearest plane first, skipping hidden back faces, and now honours 2D transforms.
`HtmlView.get_paint_stats()["viewports"]` counts the layers' offscreen viewports.

## World-space UI and HDR brightness (task 198)

`view/html_view_3d.*` (`HtmlView3D`) owns an internal SubViewport, HtmlView, MeshInstance3D and VisibleOnScreenNotifier3D. The
HtmlView's `painted` signal (emitted when `CanvasPainter::Stats::untouched` is false) sets the viewport to UPDATE_ONCE in the same
frame; Controls in slots are watched through draw, visibility_changed and item_rect_changed. A panel no camera sees is not drawn
and its page is paused. With mipmaps the render target is blitted into a DrawableTexture2D in a `request_frame_drawn_callback` and
`generate_mipmaps()` runs (one frame behind); headless, mock, dummy and Compatibility have none. The page is premultiplied, so the
surface blends premultiplied: a transparent surface scales `SPECULAR` by the page's alpha (the blend adds lighting as it is, so the
default specular term showed the sky as a faint lighter rectangle where the page is empty), and the blit into the DrawableTexture2D is
a `texture_blit` shader with `blend_disabled` (`BLIT_SHADER_CODE`, listed for the bake as `html_view_3d_blit`): the default blit blended,
which multiplied the premultiplied edges by their alpha again and kept whatever the texture held where the page is empty, scrambled
glyphs from a new texture's memory included (task 770; `tests/view3d_pixels/run.sh`). Picking is analytic (plane, cylinder, brute-force triangles for a custom mesh). Pointers push
`InputEventMouse*` with `push_input(e, true)`, one owner at a time (a held button keeps the page); `view/html_pointer_3d.*` is the
laser node. `view/html_view_hdr.cpp`: `HtmlView::paper_white`, `_compute_hdr_multiplier()` and `CanvasPainter::set_brightness` (a
modulate on the root item); the multiplier is exactly 1 unless the window's HDR output is on and the view's viewport is a HDR 2D one.
Tests are `[HtmlUI][World]` and need `[SceneTree]` in the name.

## The view's canvas item settings (task 643)

The page is canvas items below the view's own item. The canvas renderer passes the visibility layer (an item that is culled takes its subtree with it) and the modulate down; the light mask and the material are an item's own, so `HtmlView::_sync_canvas_item_state()` (every internal-process tick and before each replay) hands them to the painter: `CanvasPainter::set_light_mask()` (every item `_new_item()` makes, and a walk of the retained tree when it changes, `Node::light_mask`), `set_page_size()` and `set_page_material()` (the view's material, or the one `use_parent_material` walks up to as the renderer's `material_owner` does). With a material the root node owns a viewport of its own (`_setup_page_viewport()`: `root->viewport`, `root->canvas`, `root->item` in it scaled by the render scale), and the picture is drawn by `root->anchor` (the `page_picture` shader: premultiplied, takes the modulate's colour) inside `root->extra_item`, a TRANSPARENT canvas group that has the material and sits where the root item sits without one. The group holds only that one item, so what the page needs groups for (rounded clips, filters, masks) is not nested in a group, the way a filter layer holds a viewport's picture. `Node::is_group` is set on the root, so no shader clip or folded filter is made below it (the world matrix is not the viewport's), and viewports below the root take the page's viewport as their parent (`_viewport_parent()`). The shader reads the page through `hint_screen_texture`, as under a `CanvasGroup`. Changing between no material and a material drops the retained tree (`clear()`, the view repaints it); one material for another is `canvas_item_set_material` on the group. Items in a viewport of their own are in another canvas, not reached by the scene's lights. A `shader()` picture of the page (`HtmlShaderPicture`) takes the page's viewport as its parent once the page has one (`get_page_viewport()`), so it is rendered before the page; the first build after a material is set still gave it the view's. Tests: `[HtmlUI][CanvasInherit]`, and `tests/canvas_inherit/run.sh` (pixels on the three renderers, against a ColorRect for the lights).

## Clipping and masking (task 180)

A clip-path is a `PAINT_PUSH_CLIP` around the element's painting, inside its opacity, filter and transform layers.
`paint/clip_geometry.cpp` resolves the shape against a geometry box into a rounded rectangle or a polygon (rings, at most 120
vertices, `ResolvedClip`); hit testing uses the same resolution. A rounded shape or a polygon is a CLIP_ONLY canvas group drawn by
the mask shader (a polygon row kind with anti-aliased edge distance); a plain rectangle is a scissor, or the mask shader when the
layers above it rotate or skew (`PaintOp::force_mask`).

`mask-*` is `DisplayList::masks` (`MaskSpec`, at most four layers plus a folded clip-path layer). A mask layer is a
`PAINT_PUSH_LAYER` with `mask_index`: a transparent canvas group whose own draw is one quad, run by the mask-layer shader, which
reads the layers from ops-texture rows (a header row with per-layer kind, row offset, composite and luminance; gradient layers are
the painter's gradient rows; an image layer is one row; a folded clip-path is a rounded-shape row or polygon rows). Keys hold only
structure; geometry is `MaskSpec::hash` and a change rewrites rows in place. A rounded clip group, a filter, a material and a mask
each count toward `real_depth`, because the engine's canvas groups do not nest: inside one, a rounded clip is its rectangle and a
mask is not drawn.

Text stroke is `PaintOp::stroke_*`: the text server's outline ring drawn at 2 to 4 times the size and scaled back (the ring is whole
pixels, half the stroke wide per edge). `-webkit-box-reflect` paints the element again under a flip layer with its fade as a mask
layer inside the flip; `reflect_depth` stops reflections reflecting. `used_preserve_3d()` also flattens for clip-path, mask and
box-reflect. Tests: `[HtmlUI][Clip]`, `[HtmlUI][Mask]`; pixel fixtures `clip_*`, `mask_*`, `text_stroke`, `box_reflect`.

## Anchored containers and tooltip tails (task 235)

`container-type: anchored` (`ComputedStyle::container_anchored`, bit `CONTAINER_AXIS_ANCHORED` in `query_axes()`) makes a box answer
`@container anchored(fallback: ...)` (Chrome's: the `PositionTryOption` layout used, or `none`) and the engine's
`anchored(-godot-side: top|right|bottom|left|overlap|none)` (the side of its default anchor the final border box is on, from
`AnchorSession::side_of()`). `layout_anchored_box` records both in `LayoutTree::anchor_placement` after the last trial;
`HtmlView::_sync_container_sizes()` reports them to `StyleEngine::set_anchored_state()` in the container-size loop (after layout,
again after `_apply_scroll_offsets()`, and at the start of `_update()` for a pending scroll), and descendants and pseudo-elements
restyle only when an answer changes. Re-placement on scroll starts from `LayoutTree::anchored_base` (the style before any fallback).
Extension: a `::before`/`::after` with no `position-anchor` resolves its default anchor to its originating box's
(`AnchorSession::default_anchor_box()`), so `anchor(center)` in a tail aims at the item and follows a shifted tooltip. The tooltip
tail recipe is in `examples/context_menu/theme.css`, not the UA stylesheet: any `@container` rule there would turn off style sharing
on every page.

## Counter styles (task 205)

Counter styles live in `style/css_counter_style.{h,cpp}`: `CounterStyleDef` (the descriptors) and `CounterStyles` (the author's
`@counter-style` rules over the predefined set: the spec's own rules in `style/ua_counter_styles.css`, generated into
`ua_counter_styles.gen.h`, plus native Chinese longhand, `cjk-ideographic` and `ethiopic-numeric` algorithms), reached through
`StyleResult::counter_styles`. `ComputedStyle::list_style_type` is a keyword id (0 to 14) or 15 named / 16 string / 17 `symbols()`,
with the name, string or canonical `symbols()` text in `list_style_ref` (`ContentItem::style` and `style_ref` likewise); layout looks
the name up when it writes a marker or evaluates `counter()`. `CounterOp` gains `reversed` and `has_value`; a reversed counter with no
value gets its start from `ReversedScan` in `layout/box_tree.cpp`. `HtmlView.register_property()` registers into
`StyleEngine::Impl::script_registered`, applied after every `@property` rule when the index is rebuilt (`make_registration()` is
shared with `@property`).

## Picker and Styles pane (task 230)

`editor/style_patch` (pure: `StylePatch::compute`, result `StylePatchResult`) turns (file text, declaration, edit) into one text
patch plus the sheet text or attribute value the page takes over; a declaration is checked against the file text first, so a file
that changed since the page loaded it is refused. `editor/style_model` builds the Styles pane's sections (strongest first, struck,
switched off, inherited) from `HtmlElement.get_matched_declarations` and `get_inherited_declarations` and maps the pane's edits back;
`editor/html_ui_styles_pane` is the pane shared by the UI main screen and the debugger tab; `editor/style_files` reads and writes the
files and patches an open, unsaved script-editor buffer instead of the disk. Switching a declaration off comments it out in place.
`HtmlView.edit_sheet_source` hands the running page the patched sheet text, which is how renames, additions, toggles and new rules
apply live; inline `style` edits go as attribute edits. Inspector additions: edit kind `{kind: "sheet_text", sheet_index, text}`;
`get_element` also returns `inherited` and `sheets`; matched entries carry `specificity`. New script API: `edit_sheet_source`,
`get_sheet_list`, `get_inherited_declarations`, `get_computed_styles`. Tests: `[HtmlUI][Tooling][EditorTools]`.

## Quirks mode, legacy attributes and used values (task 206)

`Dom::CompatMode` (`COMPAT_NO_QUIRKS`, `COMPAT_LIMITED_QUIRKS`, `COMPAT_QUIRKS`) is set by `html_parse_document()` from lexbor's
doctype algorithm and read through `get_compat_mode()`, `is_quirks_mode()` and `has_line_height_quirk()`.
`StyleEngine::set_quirks_mode()` registers a second user agent sheet (the quirks rules) after the first. `Box::content_height` (and
the cache entry) is what a block container's content needs whatever height it was given: a table cell centres it in its row.
`VerticalAlign::BASELINE_MIDDLE` is `-webkit-baseline-middle`. `layout/layout_used_values.*` (`layout_used_value_text()`) turns a
property of a box into its used value for `HtmlView.get_computed_style()`, so getComputedStyle answers used values for sizes,
margins, paddings and insets once a box exists (tests that want the declared computed value read it through the style engine).
Link colours: `css_document_link_color()` (style/presentational_hints.h) is the colour behind `-webkit-link` and
`-webkit-activelink`; the style engine drops its shared styles when the body's link or alink changes. Presentational hints for
`section` and `row` carry `border-color: inherit` when the table has `border`, `rules` or `bordercolor`.

## Web Animations, Tween bridge and motion path (task 202)

Script API: `HtmlElement.animate()`, `get_animations()`, `css` (an `HtmlCss` proxy), `css/<prop>` and `style/<prop>`,
`get_transformed_bounding_rect()`; `HtmlView.get_animations()`, `get_timeline_time()` and `css/<selector>/<prop>` properties (the
editor lists `css/#id/<prop>` for the first 64 elements with an id, never stored). `HtmlAnimation` and `HtmlCss` are abstract
handle classes. `StyleEngine` gains `create_script_animation`, `get_animation_info`, `get_animations`, `animation_command`,
`set_animation_timing`, `set_animation_keyframes`, `get_animation_keyframes`, `get_animation_properties`, `get_timeline_time`,
`get_script_animation_count` and `take_animation_events` (finish, cancel, remove for Animation objects, kept apart from
`take_events()`, which stays the document's transitionend/animationend). Every animation (transition, CSS animation, script) has an
`AnimClock` (local time, anchor, rate, paused) and a `uid`; a restyle toggles a CSS animation's pause only when
`animation-play-state` changes, so a script pause survives. Script animations start on the next frame (pending), apply after CSS
animations and under transitions, and sample through `anim_sample_keyframes` like CSS ones. Motion: `ComputedStyle::motion`
(`MotionStyle`, about 0.5 KB with an embedded `BasicShape`: a candidate for a pointer in task 203), geometry in
`style/motion_path.*`, parse/serialise/mix in `style/css_motion_path.cpp`, the matrix `T(P-o) R(theta) T(o-a)` between the
individual transform properties and `transform` (`css_element_matrix(style, rect, const MotionBoxes *)`,
`transform_motion_boxes()`); `has_transform()` is true for an offset path.

## Binding: handler arguments, interpolation, bind:html (task 212)

Handlers on something else: `on:click="gm.load_scene('menu')"` splits at the last top-level `.` before the last top-level `(`
(`parse_on_value`, `OnHandler::receiver`). The receiver is a `%UniqueNode[.path]` (on the view, then its owner) or any expression
`ViewBindings::evaluate_at()` reads: the model first, then an autoload (`ProjectSettings` autoload, the node under the tree's root)
or an engine singleton (`Engine.get_singleton_object`), then the view and the scene owner as Expression bases (`get_tree().root`,
`$Panel`). A model member of the same name wins over an autoload; an autoload that is not running is `ST_UNAVAILABLE` in a binding,
not an error. The event is passed after the literal arguments only when the method has a parameter left and that parameter is untyped
or an Object class `HtmlEvent` is (`event_fits_parameter`), so a typed `fade: float = 1.0` keeps its default. The language side:
`LangExpression::is_global_name` / `get_autoloads` (ProjectSettings in the editor; the language server reads `[autoload]` from
project.godot itself, uid paths through the `.uid` files, and finds a project.godot up to three folders below a workspace root),
`handler_method_token` (the method of `a.b.m(x)` is `m`), `LangModel::resolve` types an autoload root as its script, completion
lists autoload names, definition on an autoload name opens its file, and `html.unknown-handler` is not reported for an engine method
called on something.

Handler arguments: `HtmlView::_call_on_handler` evaluates non-literal arguments through `ViewBindings::evaluate_at()` (a fresh
Program compiled in the row scope found by `_scope_at()`, run with no observation); `$index` and `$item` are substituted in
`_compile()` (outside quotes) with the innermost scope's names. Interpolation is a Binding with `InterpState` (K_INTERP_TEXT on a
text node, K_INTERP_ATTR on an element); `_scan_node` collects text nodes containing `{{` only in a row clone or when the node has
a source span, never under a bind:text parent or a bind:html ancestor. bind:html is K_HTML: `_apply_html` parses with
html_parse_fragment, then `sanitize_html_children` (an allow-list; its output is never scanned). A row Scope records its bind:for
binding (`for_id`, `for_serial`) so `_assign_row_variable` writes a bare row variable into the source list.
`normalize_attribute_name()` lower-cases attribute names except after `bind:class.`; the parser recovers the original case from the
source. `ViewBindings::_where()` gives every binding message "file:line: path", trusting an offset only if the source still holds
the text there. Localisation skips what `{{ }}` wrote (`ViewBindings::is_interpolated`).

## Writing modes and ruby (task 186)

Layout runs in frames: flow, flex, grid and table layout are unchanged, and a box with a vertical `writing-mode` is laid out by them
in a turned logical frame, then mapped back. `layout/layout_frame.h`: `FlowFrame` (H, RL, LR, SLR), `FrameXf` (affine maps between
box-relative frames), `frame_to_physical`/`physical_to_frame`, `relabel_style` (a physical style seen from a frame; copies live in
`LayoutTree::frame_views`), `char_is_upright` (UAX #50, `layout/vertical_orientation.inc` from `gen_vertical_orientation.py`),
`upright_glyph_advance`. `Box::frame` is the box's own flow, `view_frame` the frame of `Box::style` while laying out, `pstyle` the
physical style, plus `orthogonal`, `frame_root`, `rel_done`, `scroll_min`/`scroll_position()`. `FlowCtx::assign_frames()` relabels
after the box tree is built and `restore_frames()` undoes it before overflow and scrollbars. `LayoutEngine::layout_cross()` lays a
box out in its own frame (orthogonal-flow sizing, fallback inline size from `phys_viewport`), maps its subtree with
`FlowCtx::map_frame_subtree()` and sets `rel_done`; `intrinsic_cross()` answers min/max-content across frames; `layout_root()` turns
the page when `html` is vertical. Text fragments carry `flow`, `baseline_x`, `central`, `alpha_baseline`, `orientation`,
`combined`/`combine_scale` and `inset`; `LineBox::baseline_x`. Ruby: `restructure_ruby()` (box_tree.cpp) groups a `display: ruby`
element's children into columns (`Box::ruby` 1 column, 2 base, 3 annotation); `FlowCtx::layout_ruby_column()`
(layout/ruby_layout.cpp) lays them out, and `Box::ruby_top/ruby_bottom` count only on a first or last line. A document with ruby or
a vertical box sets `LayoutTree::has_flows`; `layout_incremental()` maps the tree back by the inverse of the root map
(`frame_to_physical(root_frame, turned_viewport)`), calls `assign_frames()` again, lays out with the cache (confined regions only
when the region's `view_frame` equals the root frame), then maps and restores (task 253). Form controls keep
`writing-mode: horizontal-tb` (UA rule). Contract: `ComputedStyle` gained `writing_mode`, `text_orientation`,
`text_combine_upright`, `ruby_position`, `ruby_align`, `text_emphasis_*`; `Display` gained `DISPLAY_RUBY*`;
`css_logical_to_physical(prop, rtl, wm)`; `StyleContext::wm`; `LayoutEngine::phys_viewport`. Harness: `<meta name="parity-tolerance"
content="px">` in a parity fixture, and a `blur` (px) key in pixel `tolerances.json` for text. TextServer is used only for the `vert`
feature, vertical advances and VORG; it has no per-run orientation, UAX #50 or text-combine, and no `vkrn` in horizontal shaping.

## Drag and drop: Chrome's order, transformed ghosts, pads into Controls (task 216)

`DragDrop::only_over` is Chrome's should_only_fire_drag_over: a step that changes the target sets it, and the next step is a bare
dragover. `_finish` does the release update and the unaccepted path (`drag`, `dragleave`); keyboard drags skip the release update.
The default dropEffect for `all`/uninitialized effectAllowed is copy. `ctrl_target` plus `native` is the pad's Controls state: native
means the Viewport's drag is in progress, and put down branches on `ctrl_target` (`gui_perform_drop_at`) or the page (`_finish`, then
`gui_cancel_drag`). A touch hand-off with emulate_mouse_from_touch off pushes `DEVICE_ID_EMULATION` mouse events from
`DragDrop::_push_mouse`; `Touch::ignored` marks fingers put down during a touch drag. `HtmlView::_visual_rect_of(node, scroll)` is
the transform-aware border-box bounding box (3D context participants through their plane matrix); the ghost replays ancestor layers
and copies every display-list table. `tests/dragdrop_trace/record.mjs --out chrome_trace.json` re-records the Chrome trace that
`[HtmlUI][DragDrop][ChromeTrace]` replays (27 scenarios). Not done: drags between HtmlView3D panels (needs a coordinator, task 252).

## Viewport overflow, text-wrap, hyphenation, box-decoration-break (task 214)

Overflow propagation: `ComputedStyle::overflow_propagated`, `propagated_overflow_x/y` and `specified_overflow_x()/y()`; the body's
`overflow_x/y` is the used value (visible) when it passed its overflow to the viewport, and `StyleResult::viewport_style(dom)` is the
style whose overflow and scrollbar properties the viewport uses (the root's or the body's). `StyleEngine::update` restyles the root's
children when its overflow turns visible or stops being visible. `ComputedStyle` gains `box_decoration_break`, `hyphenate_character`,
`hyphenate_limit_word/before/after`. Inline layout: `Ifc::virt` marks offsets only the dictionary breaks at, `Ifc::hyph[o - 1]` is
the hyphen width of a line ending at `o`, `Ifc::last_word_start` is the last-word rule, `Ifc::clone_start[o]` the edge a cloned box
repeats on a line starting at `o`; `Piece::synthetic` marks repeated edges; `score_line_breaks()` is Blink's scorer (pretty and
balance; off when `clone_start` is non-empty); `line_width()` counts `clone_start` but not the repeated end edge. Paint:
`emit_inline_decor` draws border-image per fragment (strip plus clip for slice); a box with `has_border_override` ignores it.
`html_ui_stylebox_serial()`/`html_ui_stylebox_touched()` key stylebox ops, and `HtmlView::_watch_styleboxes()` connects `changed`
of each StyleBox in the display list. `layout/hyphenation.{h,cpp}` is the dictionary; the build generates
`layout/hyphenation_data.gen.h` from `layout/hyphenation/*.pat.txt` (licences there and in COPYRIGHT.txt). Parity fixtures named
`hyph_*` need Chrome's hyphenation dictionaries (chrome_dump.mjs copies `hyphen-data/`). `tests/pixel/resources_check.sh` and
`tests/pixel/resources_web/run.sh` check `-godot-stylebox` and `-godot-material` pixels per renderer.

## Emoji and system fonts (task 244)

Font fallback order: page families, theme font, per-language list, general list, (editor builds) the engine's Noto faces, then the
emoji face (`html_ui/text/emoji_font`, `FontResolver::set_emoji_font`), then the TextServer's per-glyph system fallback.
`FontResolver::is_system_fonts_enabled()` (setting `html_ui/text/system_fonts` and the platform's `system_fonts` feature) decides
whether SystemFonts and that fallback exist: when false every FontFile in the chain gets `allow_system_fallback=false` (a private copy
for the theme default), which is also how native tests run the web export's path. Emoji presentation runs (the text server's
`ScriptIterator`, tag sequences included) skip text faces while a colour face is in the list or the system fallback is on. Engine
fixes that reach Controls too: `OS_LinuxBSD::get_system_font_path_for_text()` no longer counts the terminating NUL in the fontconfig
charset (it picked a font mapping U+0000 and drew a hex box), `_find_sys_font_for_text` ignores variation selectors, ZWJ and tags
when querying, and `ScriptIterator` keeps U+E0020..E007F in the emoji run. Colour bitmap emoji are ~0.79x Chrome's size (Godot
scales a strike by its width): task 255 changes that for HtmlView only. `tests/pixel/emoji_run.sh` is the Chrome comparison and
`tests/fonts/TestEmoji.ttf` the test colour face.

## Pixel-snapped boxes and collapsed borders (task 247)

Painter: `PAINT_BOX`, `PAINT_OUTLINE` and `PAINT_FOCUS_RING` rects snap to whole pixels (`snap_box_rect`, Blink's
PixelSnappedIntRect); the display list keeps the layout's fractional geometry, so hit testing is unchanged, and gradient/image layers
and the mask path do not snap. The border ring is `max(cov_o - cov_i, 0)` (the old `cov_o * (1 - cov_i)` left a hairline on a side
without a border at a fractional edge). Collapsed borders: `resolve_collapsed_borders` records each grid segment's winner (widest, then
style, then cell over table, then top/left first; `hidden` removes it) in `Box::collapsed_paint` (a bit per side); the display list
builder emits those lines once, full width, centred on the grid line, after the table's cell backgrounds (`emit_collapsed_borders`),
and boxes with `has_border_override` carry no border in their own op. Collapsed borders are now painted per edge (task 256, below).

## RTL scrolling, line-break, paragraph translation, tooltips, broken images (task 217)

Scrolling: horizontal RTL reuses `Box::scroll_min` (in `compute_overflow` and `layout_everything`): an RTL element or root gets
`scroll_min.x` negative and starts at its right edge; the script API (`HtmlElement.get_scroll_offset/scroll_to/scroll_by`,
`HtmlView.get/set_scroll_offset`) converts with `HtmlView::_scroll_origin()`, so it speaks scrollLeft (0 at the start edge, negative
towards the end in RTL and in vertical-rl). RTL x skips scroll snapping and its scroll-timeline progress (task 229 takes snapping).
`line-break` strict/loose/anywhere adjust break opportunities in `inline_layout` (the text server has only a global strictness).
Localisation: `TextLocalizer::localize_text` has `r_paragraph`; `Node::display_version`/`display_paragraph` make a paragraph's text
nodes ask again when the DOM changes; `ViewLocalization::_paragraph` caches per root by DOM version and localisation generation; a
paragraph is one message with `[n]...[/n]` and `[n/]` markers. Tooltips: `view/html_view_tooltip.{h,cpp}` (an internal
`-godot-pe-tooltip` under the root, `Dom::top_layer_add`, `set_implicit_anchor`); `sync_side()` runs in the post-layout place loop and
sets `data-side`, which the UA rules read (never `@container` in the UA sheet: it turns off style sharing for every page). Broken
images: `build_alt_fallback()` in `layout/box_tree.cpp`; the icon box is `BOX_REPLACED` with node=img and
`pseudo=PSEUDO_ELEMENT_BEFORE`. An inline-block with `overflow: clip` keeps its content baseline. `view/html_locale_format.*` holds
`format_currency`/`format_relative_time` (relative-time words generated by `tools/gen_relative_time_data.mjs` from Node's ICU).

## Lottie (task 245)

ThorVG's Lottie loader is vendored by `update-thorvg.sh` without jerryscript (patch 0002 refuses external image files: the loader
would otherwise open paths relative to the process) and built by `modules/svg` unless `lottie=no`; `LOTTIE_ENABLED` is defined only
for the svg and html_ui environments. `modules/svg/lottie_renderer.*` (`LottieRenderer`) renders frames to an `Image`.
`view/lottie_player.*` (`LottiePlayer`) holds the clock and one `ImageTexture` per element, updated in place only when the integer
frame or the size changes; its layout does not depend on `LOTTIE_ENABLED`. `MediaHost` keeps a `Lottie` entry per `<lottie>` and per
`<img>` whose src ends in `.json` (`wants_sync`, `_sync_lottie`, `tick(delta)` from `HtmlView::_frame`), loading through
`ResourceGate`; events queued during sync go out in the next tick, and a texture changed in place emits `painted` for world-space
views. `MediaProvider` gained `is_lottie`, `get_lottie_texture(node, px)` and `media_is_lottie_path()`. `emit_lottie_image` draws at
`fit_object` size times `raster_scale`, capped at 8 M px. Cost: +127 KB wasm (55 KB in the zip). Not done: offscreen culling (a
playing animation redraws while its box exists), dotLottie zips, expressions, text layers.

## The records of a computed style (tasks 682 and 683)

The members few elements set are kept out of `ComputedStyle` in records of the ones that are set together (`HTML_STYLE_RECORDS` in
`style/computed_style.h`): `inherited_ui`, `inherited_text`, `svg` (these three inherit, so a child takes its parent's box), `grid` (with
multi-column), `transform3d`, `game`, `scroll_anchor`, `clip`, `mask`, `effects` and `misc`; `motion_box` (below) follows the same
pattern. A record's box is null while all its members are initial. It is read through `<accessor>()` (a static default when null) and
written through `set_rare()` or `set_rare_at()` (an initial value into a style with no record writes nothing, so `border:` and
`list-style:` make none) or through `<accessor>_mut()`, which copies a shared record first. `css_diff_styles()` skips a record that two
styles share. An element that sets one member pays for its record only. `sizeof(ComputedStyle)` 3,080 to 1,688 on 64-bit.

Kept inline although few set them: what every box reads (`max_width`, `max_height`), one and two byte members, the transition, animation
and background layers, and the column rule (the initial style sets it and `finalize` writes it on every style).

## Motion path and binding leftovers (tasks 250, 251)

`ComputedStyle::motion_box` is a `Ref<MotionStyleBox>`: null when all five offset-* longhands are initial, copy-on-write through
`motion_mut()`, read through `motion()` (a static default when null); `sizeof(ComputedStyle)` 4832 to 4184. `offset-path: url(#id)`
is resolved lazily when the matrix is built: `MotionBoxes::url_path` is filled by `transform_motion_boxes()` from `LayoutTree::dom`
(set in `LayoutEngine::attach`; `Dom::get_element_by_id` is const, `id_index` mutable), taking a path's `d` or a basic shape's
outline, ignoring its `transform`; anything else is an empty path, another file nothing. `ray(... contain)` takes half the element's
longer side off the length (Chrome's rule, whatever the angle). `Length::percent_unit` (not in `==`) is OR-ed through
`css_lerp_motion` so a mixed % and px distance serialises as `calc(0% + 25px)`; `border-box` is dropped after a shape, ray or url.
Ended transition handles report `finished` at delay plus duration (`StyleEvent::elapsed_time`); `anim_drop_transition` cancels a
replaced one. Handlers: `HtmlView::_get_on_handler` looks in the component script, the view script, the scene owner, then the
nearest `HtmlElement.model` and `HtmlView.model` (`OnHandler::via_model`, `ViewBindings::find_model_method`, looked up again each
event). `evaluate_at(..., const Variant *p_event)` passes `$event` as the `__html_event__` Expression input and runs handler
arguments with `const_calls_only=false` (bindings stay const; Expression only enforces that on built-in types). `Node::from_template`
marks component-template text so `_scan_node` interpolates it in the component's scope. `normalize_attribute_name` keeps case after
`bind:class.` and `bind:style.--`, and `HtmlElement.set_style`/`get_style` keep custom property names as written.

## Emoji at Chrome's size (task 255) and the test theme trap (task 259)

Colour bitmap emoji are sized like Chrome's: `FontFile` and `SystemFont` have `bitmap_scale_by_ppem` (TextServer
`font_set_bitmap_scale_by_ppem`, default false, so Controls keep Godot's scaling by the strike's width, 136 px for Noto Color Emoji,
0.79 of Chrome's height), and `FontResolver` sets it: in place on fonts html_ui makes or is given as a page's own
(`make_system_font`, `register_font_face`), on a private copy (`emoji_sized`, cached by instance id) of fonts shared with Controls
(theme default, project fallback and emoji fonts). A system fallback font takes the setting of the font it falls back from.
`inline_layout.cpp` (`Ifc::used_fonts`) makes a `line-height: normal` line as tall as the rounded ascent and descent of every
fallback font its glyphs use (measured at 1000 px and scaled), except in ruby annotations. Tests: `TestBitmapEmoji*.ttf` (CBDT, made
by `tests/fonts/make_test_bitmap_emoji.py`), parity `text_bitmap_emoji_*`, `[HtmlUI][Emoji]`, `emoji_compare.py` (colour height
0.90 to 1.10). A test that creates a Control must be tagged `[SceneTree]`: `test_main` finalises ThemeDB after every case and only
`[SceneTree]` cases initialise it again, so an untagged case crashes in `ThemeContext::get_themes()` (task 259,
`test_html_ui_font_state.h`). Games are not affected.

## Quirks and used-value leftovers (task 249)

`layout_used_value_text()` takes logical properties and maps them with the style's own direction and writing mode, and answers the six
two-sided logical shorthands; a fixed margin or padding is never replaced by the used value (Blink). `Box::grid_used[2]`
(`GridUsedAxis`: valid, subgrid, `sizes` in px, `names` per line) is written at the end of `GridLayout::run()` by
`record_used_tracks()`, cleared for masonry, and read for `grid-template-columns`/`-rows` (fr and % tracks can differ from Chrome by
1/64 px: Chrome floors). `StyleContext::quirks` is set by `StyleEngine::Impl::make_context()`: `css_apply_longhand()` wraps
`css_apply_longhand_impl()` and in quirks mode turns bare numbers into px for `quirks_takes_unitless_length()`'s list and retries
colours as hashless hex; `css_expand_shorthand()` re-validates other shorthands' parts without the quirk. `Impl::quirk_name()`
lower-cases class and id keys in the rule index, ancestor filter and sharing fingerprint, the class/id invalidation sets widen, and
`css/selectors.cpp` compares id and class without case when `Dom::is_quirks_mode()`. The :hover/:active link-only quirk is in
`_match_compound()` (`g_match_depth <= 1 && g_has_depth == 0`), with `fp_add_quirk_link_leaf()` for style sharing.
`FlowCtx::layout_block()` computes `quirk_fill` once and passes an auto-height block's own `p_cb_height` down in quirks mode.
`distribute_rowspan()` (`table_layout.cpp`) ports Blink's DistributeExcessBlockSizeToRows; a cell's `height` is a minimum.

## Cascade and view transition leftovers (task 228)

First line: `InlineRun::emit_first_line_background` (`layout_inline`) stores the ::first-line background in `Box::first_line_style` (only the declared `background-*`, from
`FirstLinePlan::decor`) and one `Box::inline_fragments[0]` rectangle (the ::first-line font's ascent+descent); `emit_first_line_decor`
paints it before the inline content, and the multicol mover shifts it. `InlineBuilder::transform_char`/`map_case` do full case
mapping through `TextServer::string_to_upper/lower` (cached), and `FirstLinePlan::transform` applies on top of the box's own result
(`Ifc::prev_letter_fl`); the text may change length, so `n` in `InlineRun` is mutable. `revert-layer`: `layer_key(rank)` is
(tier, layer); `compute_style` re-runs `collect_matches` into `Impl::rollback_cascade` with `revert_cap_prop`/`revert_cap_key`, and
`CascadeResult::revert_layer_seen` turns style sharing off. `@import` conditions: `StyleSheetEntry::import_rules` holds the chain and
`Impl::import_conditions_match` (supports, then media) runs in `register_sheet`. Nested `@scope`: the prelude is parsed with the parent
rule; no prelude gives a never-matching start (`:not(*)`, as Chrome). View transitions: a `Snapshot` is a transparent viewport
(UPDATE_ONCE, device pixel scale) with a quad and a material, `over` by default and `pair` (summed, clamped) when both images are
plus-lighter. `tick` calls `_refresh_new` when `HtmlView::display_list_serial` moved (live new state); `_set_geometry` writes
`--godot-vt-left|top|width|height`, read by the UA group rule through `var()`. `start()` is `_capture_old`, the callback, `_freeze`
(while a returned Signal or coroutine runs, 4 s limit) and `_begin_animation`; `wait_ready/finished/update_callback_done` return a
Signal that fires however late. Navigation: `StyleEngine::get_view_transition_navigation()` (from `@view-transition`, honouring
`@media` and layers); `before_load` in `load_html_string` captures and freezes, `navigation_commit` decides after the first update;
`HtmlView::suppress_navigation_transition` covers hot reload; `view_transition_started` signal. Tests: `tests/pixel/vt_run.sh <page>`
compares transition frames with Chrome.

## Default form control appearance (task 248)

An unstyled control looks like Chrome 159 on Linux (Arial 13.333px). The native look is `-godot-edge-color` (non-inherited, UA use):
a 1px ring on the border-box edge, over the background and under the content, drawn over a transparent 2px border that stays in
layout, so widths and heights are Chrome's. `:-godot-themed` (UA sheet only, beside `:-godot-native`; `PSEUDO_THEMED`) is dropped for
`appearance: none` and for an author-styled control (`author_styled_control()` in `style_engine.cpp`, `CascadeResult::styled_control`):
`ComputedStyle::appearance` 3 means auto with the native look taken away; it reads back `auto`, and parts follow the control. Checkbox,
radio, range and file keep the native look via `!important` UA rules. `color-scheme` is applied first in `css_property_apply_order`,
sets `ComputedStyle::scheme_dark` against `StyleContext::prefers_dark`; dark system colours are `css_dark_system_color()`;
`-godot-accent`/`-godot-accent-text` are the native accent keywords. Text field widths: `layout/font_control_metrics.cpp` reads OS/2
and head from the primary FontFile (TTF/OTF/TTC, WOFF2 through brotli); `font_control_char_width()` holds Blink's rule. Fieldset
borders start mid-legend and break around it. Date/time fields reserve six year digits and the widest month (`_sync_datetime`). Form
text baselines use the primary face. Pixel tier: `<meta name="godot-state" content="hover:#a">` and a `region` per tolerance entry.

## Scrolling leftovers (task 229)

Classic scrollbars match Chrome 159 on Linux. `ViewScrollbars::BarGeometry` gains `thumb_visual` (the inset drawn thumb; `thumb` stays
the hit rect across the whole bar), `thin` and `start_disabled`/`end_disabled`; `ScrollbarBarVisual` gains `arrows[2]`
(`ScrollbarArrow`), drawn as whole-pixel rows. `palette(style)` picks the colours from `ComputedStyle::scheme_dark` (task 248's
`color-scheme`). Touch presses go through `ScrollController::bar_touch_press/drag/release`, sharing `_bar_press`/`_bar_drag_to` with
the mouse. Snapping uses `snap_flow(frame, rtl)` for the container's axes and start side, converting candidates with `scroll_min`.
`Box::hit_ink` (set in `compute_overflow`) and `LayoutTree::refresh_hit_special` let `hit_box` skip children whose ink cannot hold the
pointer (not under transform, fixed, sticky, perspective, preserve-3d or anchors); `layout_stamp` and
`StyleEngine::get_hit_stamp()` invalidate it (the hit stamp moves when an element gains or loses a transform, `backface-visibility: hidden`, `position: fixed` or `sticky`, not with every frame of an animation: `ComputedStyle::hit_special()` is what it watches, task 705), and `hit_pruning` can be switched off for the exactness test (7.46 ms to 0.04 ms on
5,000 rows). `Box::rel_shift` records the relative offset, so end padding (now scrollable overflow, as Chrome) counts a box where the
flow put it. Pointer motion and press use `_update_if_pending()`. The `animation` shorthand takes no timeline and resets
`animation-timeline`/`animation-range`. Pixel harness: `<meta name="pixel-actions">` (scroll, move, down, up, wait), `sb_*` fixtures
run Chrome without `--hide-scrollbars`, and `tolerances.json` takes `*` prefix keys and a `worst` channel limit.

## Stylesheet variables and colour pickers (task 261)

`style/stylesheet_variables.{h,cpp}` is the pure scan (`StylesheetVariables::scan_text` over a `.css` or the `<style>` blocks of a
`.html`; `StylesheetVariableIndex` with `resolve`, `find_variable`, `resolve_color`, `resolve_tokens` for any value type, and
`substitute`). It uses the module's CSS parser, `css_substitute_var` and `css_parse_color`, has no editor dependency and runs on any
thread. Lookup for a `var()`: same rule, root rules (`:root`, `html`, `*`, `body`) of the same file, root rules of other files (last
by path wins), any rule of the same file, any rule; a cycle invalidates every member; `currentcolor`-dependent values are dropped.
`scene/gui/named_color_source.*` (`NamedColorSource`) is the engine hook: `ColorPicker` shows each source (per picker or global via
`add_global_named_color_source`) as a foldable, filterable section and emits `named_color_picked` before `color_changed`.
`editor/stylesheet_colors` is `EditorStylesheetColors`, a global source over `EditorHtmlLanguage`'s variable index (no scan of its
own since task 289) publishing a resolved index; `value_to_color` resolves a CSS
value with the project's variables. The Styles pane owns one popup `ColorPicker`, targets a declaration by rule key plus property,
and writes `var(--name)` for a named pick, hex otherwise. Tests: `*StylesheetColors*`, `tests/stylesheet_colors/run.sh` (windowed).
Trap: a `.css` opened in the script editor is cached as a `TextFile`, which `HtmlView` then cannot load as a `CssStyleSheet`.

## UI sound and motion path leftovers (tasks 225, 260)

Motion path: `transform_motion_boxes()` asks `svg_target_is_rendered()` (`transform_context.cpp`, reading `LayoutTree::styles`, set in
`LayoutEngine::attach`) before taking a url target's path: `display:none`/`contents` on the target, or `display:none` on an `svg`,
`defs`, `symbol`, `a`, `switch`, `pattern`, `clipPath`, `text`, `foreignObject` or HTML ancestor makes it missing (a `g` or `marker`
does not, as Chrome). `compute_motion()` measures against a zero-size containing block at its origin when the element's border box is
within 1/64 px of the containing block's origin (Chrome's rule), except for the initial containing block
(`MotionBoxes::initial_containing_block`, box 0). Bindings stay const only where Expression can tell (built-ins, native objects); a
GDScript model method has no const flag and runs (documented). UI sounds: `_ui_sound_request` rate-limits on `ui_sound.clock`,
advanced by `_frame(delta)` (movie writing, pause and time scale stay in step); `_ui_sound_stream` gates every `://` key through
`ResourceGate` before its cache; `_ui_sound` skips hover, focus, change, drag and drop when `is_sound_reduced()`
(`HtmlView.reduced_sound`, project setting `html_ui/accessibility/reduced_sound`); `_sync_scopes` and `_sync_popovers` queue
`ui_sound.deferred_close`, flushed at the end of `_update`.

## Text leftovers (tasks 254, 257, 263)

Span feature keys `precise_advances` and `text_emoji_glyphs` (HtmlView only; ignored by `TextServerFallback`, not OpenType
features): the first makes `TextServerAdvanced` shape on an `hb_ot` font at 256 times the scale, so exact-fit widths break as
Chrome's (Chrome also truncates the em size to 1/64 px); the second draws a page family's own glyph for an emoji codepoint unless the
run is a sequence (VS16, ZWJ, skin tone, flag, keycap, tag). Hyphenation uses Chromium's en-US patterns and exception list
(`hyphenation.cpp` exceptions); `Ifc::rest_points` and `virt == 2` are the rest-of-word break set (Chrome hyphenates the rest of a word
after a break as its own word). `Piece::ell_leading`, `Piece::seg_rtl` and `TextFragment::ellipsis_leading` mark the leading
(RTL) ellipsis; a too-long RTL line overflows at its left. `emit_inline_decor` draws a sliced inline box's layers and shadows from a
one-line strip clipped to each fragment, and a cloned box's per fragment; the bidi reorder no longer counts a cloned CLOSE piece as a
pop. `FontMetricsPx::line_gap` comes from `layout/font_line_gap.cpp` (hhea from TTF/WOFF/WOFF2) and `line-height: normal` adds it.
`TextLocalizer::localize_order` and `Dom::get_display_element_order` let a translation reorder a paragraph's elements (box_tree
iterates in that order). Currency data is generated from Chrome's Intl by `tools/gen_currency_data.mjs`.
`FormControls::State::ell_lines` holds per-line textarea ellipsis clips.

## Media leftovers (task 233)

`layout/image_source.{h,cpp}` picks an `<img>`'s file (`select_image_source`: srcset `w`/`x`, `sizes`, `<picture><source>`, Chrome
159's rules) for layout and paint, from `LayoutEngine::media_env` / `DisplayListContext::media_env`; a device-ratio change forces
layout. `ResolvedImage::css_size` is the CSS size of an image-set() file or an SVG raster, and border-image slices in it.
`ComputedStyle::generated_image_url` (on an anonymous style) marks the replaced boxes `content` images and image list markers make
(`ContentItem::IMAGE`, `list_style_image`). `paint/svg_raster.cpp`: `html_ui_decode_data_url`; `svg_is_svg_path` accepts
`data:image/svg+xml`; the serialiser writes the SVG stroke/fill properties and `include_external()` copies elements referenced from
other inline SVGs into a `<defs>` (`in_external` keeps `currentColor` for the `use`). `layer_raster_factor()` rasterises SVG at the
layer transform's scale, rounded up to half octaves. `editor/html_ui_export_plugin` adds `.svg` sources to exports
(`html_ui/export/svg_files`), because the editor imports `.svg` as a texture.

`<video controls>` uses the form-part mechanism: `view/video_controls.{h,cpp}` builds, refreshes and drives the parts, UA rules are
`style/ua_media.css` (appended to the UA sheet in `style_engine.cpp`), and `::-webkit-media-controls*` is rewritten to
`-godot-pe-media-controls*` in `css/selectors.cpp`. The parts are children of the video's replaced box (a positioned containing block
when it has children); `fit_parts()` re-evaluates Chrome's width tiers after layout. A rule whose subject is a `-godot-pe-*` part is
bucketed by tag even with a class or id. The parts hide by a class on the part itself (`.hide`, `.show`), never on an ancestor part:
an ancestor-class rule in the UA sheet registers descendant invalidation and makes every class change on any page restyle more
elements (the container-query restyle counts catch it). Those classes are internal; authors use Chrome's part names. `MediaHost`
keeps `muted` and `volume` apart, shows the first frame of a video with no poster, and fires `volumechange`, `seeked` and
`timeupdate`. Fullscreen is the top layer. `view/html_font_display.{h,cpp}` runs font-display's periods (`FontDisplay`), driven by
`HtmlView::_frame`; `FontResolver::block_family` hides text of a blocked family.

Font families are shared by every view, so a view in a block period hides that family's text in all of them. `FontResolver` gives each
release a serial and `HtmlView::_tick_fonts()` draws the text again in every view that has not seen it (task 470). A font the process
already holds (`ResourceCache`) is registered at once, with no block period.

What the style engine keeps by `NodeId` (the running animations) must not outlive the element: the next node made takes the same id in the
same frame. `Dom::take_destroyed_elements()` lists them and `StyleEngine::Impl::forget_destroyed()` drops them before anything is looked
up (task 467).

## Language service and project index (task 273)

`language/` is the pure C++ HTML/CSS language service behind the editor features of task 268 (highlighting, completion, hover,
problems, usages and rename, outline, an LSP, web-types). It compiles into editor builds only, has no editor, node or main
thread dependency, and uses the module's own parsers: the CSS tokenizer and parser (`css/css_parser.cpp`), `css_lint`, the
tolerant HTML scanner `HtmlSourceTree::scan` (`editor/html_source_tree.cpp`, extended with the ranges below) and 261's
`StylesheetVariables`. There is no second parser: a feature that needs a range the parsers do not record adds it there.

**One file: `LangDocument::analyse(path, text)`.** Pure, so any thread; the result is an immutable `RefCounted` snapshot, shared by
any number of readers. The path's extension picks the language (`.html`/`.htm`, `.css`, `.gd`/`.gdb`; anything else is an empty
document). Offsets are code points of the text (SourceSpan's unit); `LineIndex` converts to 0-based line/column, and to UTF-16
columns for an LSP. A document holds:

- `get_regions()`: where the language changes. Region 0 is the file; `<style>` text (`REGION_CSS_SHEET`), `style=""`
  (`REGION_CSS_DECLARATIONS`, parsed as the body of `*{}`, so its sheet's `base` is 2 before the value), `<script>` text, `bind:*`
  values (`REGION_BINDING`), `on:*` values (`REGION_HANDLER`) and every `{{ }}` (`REGION_INTERPOLATION`) each have one.
- `get_tokens()`: sorted, never overlapping, covering everything except white space between tokens; one kind per token
  (`LangTokenKind`, `lang_token_kind_name()`), so a highlighter or an LSP semantic-token provider reads it as it is. A comment is a
  token; a class selector is one token including its dot; `!important` is one token; an unclosed block, string or comment still
  gets tokens for everything and a diagnostic.
- `get_sheets()`: every parsed `CssStyleSheetData` with its CSS tokens and `base`. `CssStyleSheetData` now also keeps
  `error_offsets` (where each parse error was) and `dropped_rules` (rules the parser rejected: an invalid selector, an at-rule
  that needs a block), so what the cascade ignores still has a place in the editor. `CssWarning` has `range_begin`/`range_end`.
- `get_tree()`: the `HtmlSourceTree`. Besides the old spans it has, per element, `name_span`, `end_tag_span`,
  `start_tag_unterminated`, `self_closing`, `implicit_end`; per attribute `name_span`, `quote`, `has_value`, `unterminated`; per
  comment `unterminated`; and for the tree `directives` and `stray_end_tags`.
- `get_symbols()`: sorted by position. `LangSymbol { kind, role (declaration or usage), site, name, range, context, detail }`; `range`
  is exactly the name's characters (a class without its dot, an id without its hash, the path inside `href="#hero"`), so a rename
  edit replaces it. Kinds: class (declared by a selector, used by `class=""`, `bind:class.x`), id (declared by `id=`, used by `#x`,
  `for=`, `href="#x"`, `aria-labelledby`), custom property (`--x:` and `@property` declare, `var()` uses), keyframes
  (`@keyframes` declares, `animation-name` and `animation` use), font family (`@font-face` declares, `font-family` uses),
  component (the index declares it from its file, tags use it), handler (`func` in a script declares, `on:evt="name(args)"`
  uses), model (the root name of a `bind:`/`{{ }}` path, not a `bind:for` row variable or `$index`; `detail` is the whole path),
  member (a script's `var`/`const`/`signal`/`enum`), slot, and path (`href`, `src`, `url()`, `@import`).
- `get_diagnostics()`: css_lint's findings with exact ranges (code `css.syntax`, `css.invalid-selector`, `css.unknown-property`,
  `css.invalid-value`, `css.unsupported-at-rule`, `css.unclosed-comment`), plus markup findings (`html.unclosed-tag`,
  `html.unterminated-tag`, `html.unterminated-attribute`, `html.unterminated-comment`, `html.unexpected-end-tag`,
  `html.duplicate-attribute`, `html.unknown-binding`, `html.empty-handler`, `html.empty-binding`, `html.interpolation-unclosed`,
  `html.interpolation-empty`). A code is stable: a quick fix keys on it, and css findings carry `property`, `value`, `selector`.
- `get_outline()`: a flat tree (`parent` indices) of elements, rules, at-rules, keyframes, custom properties, script functions.
- `get_variables()`: 261's `StylesheetFileScan`, made from the sheets already parsed (`StylesheetVariables::scan_parsed`).

**What is at a position: `query_position(offset)`.** `LangPositionInfo` answers for completion, hover, go to and quick fixes:
the `LangContext` (HTML text, tag name, end tag name, the space in a start tag, attribute name or value, comment; the
binding, handler or interpolation expression; CSS top level, selector, at-rule name, at-rule prelude, keyframe selector, block,
property name, value, `!important`, comment), the token and the `prefix` of it before the caret (empty after punctuation), the
symbol under the caret, and for HTML the element, its ancestors, the attribute and its ranges and `value_offset`; for
expressions the `expression_path` (`a.b[0].c` through the identifier at the caret) and `expression_owner` (`a.b[0]`: the object
whose members are being named); for CSS the rule, `selector`, `at_rule` and `at_rule_path`, the declaration, `property`, `value` and
their ranges, the innermost `function`, and `in_var_function` with `var_name`. The CSS side reads tokens around the caret, not only
the parser's declarations, so it is right for what the parser dropped (`color: |;`, `col|`, a rule with a bad selector).
`get_token_index_at`, `get_symbol_at`, `get_diagnostics_in`, `get_tokens_in` serve a viewport.

**The project: `ProjectIndex`.** Documents analysed on any thread, an immutable `ProjectIndexSnapshot` after every change
(`get_snapshot()`: never null, stable while held, a `generation` that only grows). `update_file`, `update_file_from_disk`,
`update_documents` (a batch: one new snapshot), `remove_file(s)`, `rename_file`, `set_config` (the components folder), `clear`.
A change analyses that file and patches the previous snapshot's tables, sharing every other document. Reading:
`find_declarations/find_usages/find_all(kind, name)` (a `LangSymbolLocation` has file, symbol, line and column),
`is_declared`, `get_names(kind, prefix)` (name, declaration and usage counts, first declaration's detail: for completion and
"used in N places"), `get_unresolved_usages(path)` (classes, ids, custom properties, keyframes, handlers, slots and component tags
that nothing declares: what Problems reports), `get_components()` (tag, html and script path, `props` the script reads from its
host, `slots`, `handlers`, `members`), `get_handler_candidates(html)` and `get_member_candidates(html)` (the component's own script
first), `get_variable_index()` (261's `StylesheetVariableIndex` over every sheet of the project, resolved), and
`get_rename_edits(kind, old, new)` (every declaration and usage as `LangEdit`s, last offset first in each file; refuses names
that would break and components and paths).

**The editor: `EditorHtmlLanguage`** (`editor/editor_html_language.*`) keeps the index current from EditorFileSystem (worker
thread, per-file modification time, collapsed rescans) and emits `index_changed`.
`update_buffer(path, text)` puts an unsaved buffer into the index; `analyse_buffer()` analyses one without indexing it.

Limits and what is not here yet: a script's text is read by a line scan (top level `func`/`var`/`const`/`signal`/`enum`, no
inner classes); the handler and member lists cannot know which script a screen's scene gives its page, so they offer all of them;
`.tscn` and GDScript string uses of classes (`query_selector(".btn")`) are the usages feature's (task 281); entities in a
`style=""` value are not decoded (the raw text is parsed); an `Expression` is tokenised, not parsed. Tests: `[HtmlUI][Language]`.

## Button prompts (task 290)

`<godot-input action>` (task 194) draws built-in vector glyphs: Kenney Input Prompts (CC0, `thirdparty/kenney_input_prompts/`, only
the SVGs the table uses), turned into `input_glyph_data.gen.h` by `view/input_glyphs/input_glyphs_gen.py` and parsed into the prompt
as an inline `<svg>` 2em square with `fill: currentColor` from the UA sheet (accent paths keep their colour); `generic` pads use the
Xbox art with their own labels. Precedence: a set's texture, a set's SVG, a set's label, the built-in SVG, label text
(`html_ui/input/glyph_style` = Text skips the art). `HtmlInputDevice::note_event` applies the hysteresis: presses switch at once;
mouse by accumulated distance with a 300 ms burst gap; sticks and triggers by a per-axis Schmitt trigger
(`html_ui/input/device_switch/*`); emulated events ignored; an equal motion seen twice in one frame counts once; `set_locked`. The
family sets `STATE_FAMILY_*` (bits 27-29) on the document element for `:-godot-device(xbox|playstation|switch|generic)`. The prompt
sync polls a hash of each prompt's action bindings, the active glyph set and revision, the glyph style and the locale in `_frame`, so
a remap redraws without an event. Prompts are `role="img"` with a translatable `aria-label` ("Press {keys} to {action}",
`HtmlInputGlyphs.action_verb`). `HtmlUI.input_device_changed` is emitted from `_update`. The hysteresis clock is OS ticks, not
game time. Harness: `tests/input_prompts/` (`run.sh`, `--update`, `--mutate`, `video.sh`). The glyph data is about 24 KB gzipped in
a web export.

## Theme from a style sheet (task 262)

`Theme.stylesheet` is a `CssStyleSheet` (a real dependency, exported with the theme); no `.css` import as a Theme, so HtmlView keeps
reading the same resource. `Theme::stylesheet_resolver` (`void(const Ref<Resource>&, Theme::StylesheetResult&)`) is a hook installed
by html_ui; `Theme` owns the link state (`item_links` keyed `"<data type>/<type>/<name>"` holding `ItemLink {path, line, selector,
declaration}`, `variation_links`, default font links, variables, warnings) and the mapper never touches a Theme. Linked items are not
saved, are rebuilt on the sheet's `changed`, and setting, renaming or clearing one by hand unlinks it; a hand-made item is never
overwritten. `ThemeStylesheet::resolve_data` builds a stand-in `Dom` (`html > body > <type class=variation item=name states>`), runs a
`StyleEngine` over the sheet with the UA sheet off and reads each probe's `ComputedStyle` and `get_matched_declarations()`: an item is
set only when a rule that targets the type (not `*`, not a context selector) declared a property of its category; a variation only by
rules naming its class (a class used with several types becomes `Type_class`). Precedence, weakest first: `--Type-item`, `--item` in
a rule, declarations, `Type[item="name"]`. Parts (`tab_selected`, `fill`, row looks) and the `focus` box need `[item]` or `:focus`.
The type universe comes from `ThemeDB` class items, and `ThemeDB::initialize_theme` reloads the project theme's sheet once the default
theme exists. Variables come from 261's `StylesheetVariableIndex`. HtmlView generates `--theme-<Type>-<item>` (names the page spells
only) as a UA-level sheet in `_sync_theme_variables()`. `Control.set_theme_override_link()` stores `theme_override_links` (saved; the
value is not), resolved in `_apply_theme_override_links` from the nearest theme with the variable. The Theme editor locks linked rows
(`_lock_if_linked`) with Go to Rule and an undoable Unlink. A `.css` opened in the script editor as a `TextFile` keeps the
`ResourceCache` slot (`set_path_cache`); its save reloads the cached resource and emits `resources_reload` (this fixed bug 288), and
`ScriptEditorDebugger` forwards `.css`/`.html` reloads to a running game. Tests: `test_html_ui_theme_stylesheet.h` ([SceneTree]),
`tests/theme_stylesheet/run.sh`, `video.sh`, `export.sh`. Extension points: 264 extends `theme_override_links`, 266 adds variants in
`Resolver::run` (MediaEnvironment, the stand-in `html`), 267 uses `describe_item`/`get_items`/`get_item_kind`.

## Owner rebuilds and the minimum size (tasks 208, 211)

The changed element's parent (the owner) has the boxes of the children the change reaches rebuilt, and no others
(`FlowCtx::plan_child_rebuild`, `rebuild_child`, `get_child_boxes`, `set_child_boxes`). A child is rebuilt alone when it is a plain
in-flow block, flex or grid box before and after, in a block, flex or grid owner that is not multicol, not a table part and has no
inline content among its boxes; it can also appear (`display` from none) or go (to none) when every other child box of the owner is a
plain element box in DOM order. Otherwise all the owner's children are rebuilt (appending or removing a DOM child still does). Kept
siblings keep their layout cache, so only the chain from the change to the root is laid out again. Floats, sticky boxes and tables
other than `border-collapse: collapse` no longer force a full layout (an absolutely or fixed positioned box answers from the cache as any box does, task 398: `cache_apply()` puts its geometry back at its anchor and `layout_one_positioned()` moves it from its static position, so a page of positioned panels lays out the ones that changed, not all of them): a box that is not its own BFC misses the cache while floats are
beside it, was laid out beside floats (`CacheEntry::float_dependent`) or contains floats; table cells always miss the cache; sticky
offsets are taken off before an incremental layout (`LayoutEngine::undo_sticky_offsets`) and applied again after. Split inlines,
author counters, the top layer, anchor positioning, vertical flows and collapsed-border tables still lay out in full.
`LayoutTree::dropped_children` holds the boxes the builder leaves out of child lists (white space between blocks); `contains_float`
is not stopped at an inline box. `HtmlView` measures its minimum height with a second, incremental layout at the content's minimum
width (`measure_tree`); when the view is already that wide and no box has scrollbars, the height is read from the main layout
(`get_min_size_derived_count()`, a test seam) and the scratch tree is marked stale. `viewport_change` is still a full restyle and
layout (`style_full` dirties everything on a size change). Since 229, `compute_overflow` runs the whole-tree `hit_ink` pass after
every incremental layout (O(boxes)).

## Text effects and the typewriter (task 292)

Add a section "Text effects and the typewriter (task 292)":

`style/text_effects.{h,cpp}`: `TextFxExpr` (compiled CSS math with kinds NUM, LEN, TIME, ANGLE and PCT so a wrong channel is refused at
parse time), `TextFxEffect` / `TextFxProgram` (the computed `-godot-text-effect`, shared by the styles that have it, compared by its
serialised source), `text_fx_eval()` (one glyph, all effects), `text_fx_settle_time()`. The presets are template strings in
`text_effects.cpp` parsed by the same parser with `p0` to `p3` standing for the arguments. `ComputedStyle` has `text_effect`,
`typewriter_interval`, `typewriter_unit`, `typewriter_pauses` and the inherited `typewriter_speed`, all PAINT in `css_diff_styles()`;
`SOUND_TYPE` is the tenth sound event (`-godot-sound-type` must stay right after `-godot-sound-error` in `properties.json`).

`view/html_view_text_fx.{h,cpp}` (`HtmlUI::TextFx`, a friend of `HtmlView`, member `text_fx`): `sync()` (in `_update`, before the display
list is built: finds the elements with either property from the boxes, rebuilds the graphemes of each root's text when layout ran or the
set changed, writes the per-root state into a `TextFxFrame`; the boxes are looked through again only when layout ran or something was dirty,
not for a tick of the clock), `tick()` (in `_frame`: advances `elapsed` and the typewriter, sets `paint_soft` while anything changes), `flush_events()` (after `_update`). State is per root element (a `HashMap<NodeId, Root>` checked by node
generation); a root without a box is forgotten, so it starts again when it comes back. Text identity is a hash of the boxes' text: a
change restarts a typewriter. `HtmlView::advance_typewriters()`, `register_text_effect()`, `HtmlElement::typewriter_*` are the API;
`view/html_text_effect.{h,cpp}` are `HtmlTextEffect` and `HtmlGlyphFx`.

Paint: `paint/text_fx_frame.h` and `text_fx_paint.cpp` turn the frame into one `GlyphFx` per glyph of a text fragment (the glyph's code
point to its grapheme through `TextFxBox::grapheme_of_char`; virtual glyphs such as a hyphen follow the whole fragment), stored in
`DisplayList::glyph_fx` and named by `PaintOp::fx_begin` / `fx_count`. `CanvasPainter::_draw_glyphs()` draws glyph by glyph under a
per-glyph transform when it has them (the fast `shaped_text_draw()` path is untouched without), `_hash_op()` hashes the states, so a run is
recorded again only when a glyph's state changed (a frame of a 500 character page records one canvas item). Text with a scaling or
turning effect draws from MSDF glyphs in Auto (`TextRenderingFacts::glyph_transforms`).
Underlines, emphasis marks and the ellipsis follow what is shown.

`-godot-sound-type` must stay directly after `-godot-sound-error` in `properties.json`: the sound parser indexes by `p - CSS_PROP__GODOT_SOUND_HOVER`.

## Form parts and file inputs (tasks 221, 271)

- A text field's parts (spin, cancel, list arrow) are internal absolute children of the replaced field box. `Box::field_parts` makes the field their containing block, whose rect is `positioned_cb_rect`: the content box, one `field_line` tall and centred. `FormControls::prepare` shrinks the text area by the parts' width.
- The resize corner is a fixed internal part built as a sibling of its host's box (`build_element_box`), placed by `FormControls::place_resizers`, which scans the layout tree and is not limited to textarea hosts.
- A part's own `appearance: none` drops its `:-godot-native` rules.
- Options of a base-select select are cascaded under the picker's style (`Impl::picker_parent_*`).
- Switch parts are `-godot-pe-switch-track` and `-godot-pe-switch-thumb`, named `::track` and `::thumb` in selectors.

On the web a file input opens the browser's chooser through `library_godot_html_ui.js` (`godot_js_html_ui_pick_files`, called inside the press being handled, so the gesture is still live); chosen files are copied into the engine's in-memory file system under `/tmp/html_ui_files/<n>/`. A quick click inside one engine frame can be lost on the web (task 305).

## Shaders in CSS (task 291)

`paint/css_shader.*` loads a `.gdshader` once per path (gate-checked, `ShaderLanguage`-validated, uniforms reflected, TIME and `html_pointer`/`html_hover` detected) and builds `MaterialSpec::params` from `shader()` arguments, `-godot-shader-params` and `--shader-*` custom properties. A `shader()` background is `PAINT_SHADER_IMAGE` ops (one per tile, under a clip group when the area is rounded or cut), drawn by a leaf `Node::SHADER` whose uniforms are updated in place (`MaterialSpec::params_hash` is the spec's `extra`). A shader filter is the existing `-godot-material` layer, and must be the only function in its `filter` list. `DisplayList::uses_pointer`, `uses_time` and `shaders` feed `HtmlView` (pointer rebuilds, shader `changed` repaints) and `HtmlView3D` (TIME redraw). `css_diff_styles` reports a `--shader-*` custom-property change as paint. Unregistered `--shader-*` properties animate typed (`implicit_shader_syntax`: number list, length list, percentage list, then colour). `-godot-material` and `filter: url()` now compile-validate the shader and skip it on failure, and params that name no uniform are dropped. Not accepted in `mask-image`, `border-image-source`, `list-style-image` or `backdrop-filter`.

**`-godot-outline` and `-godot-effect` (task 661).** `-godot-outline: <width> <colour>` is `InheritedUiStyle::godot_outline` (inherited, anim kind `godot-outline`: width and colour blend, none grows from a ring of no width in the other side's colour at alpha 0; the colour is a currentcolor flag until paint). The display list builder turns it into a text stroke of twice the width under the fill (`stroke_first`) for glyphs and, in `emit_fitted_image()`, into silhouette ops (the task 548 ones) at points on a ring round a raster picture, which is why it needs no group and none of `plan_img_shadows()`'s conditions. `-godot-effect` is a shorthand (`expand_godoteffect()` in `style/style_shorthand.cpp`) for `-godot-material: url(html-effect:<name>)`, the uniforms as `-godot-shader-params` and the room as `-godot-material-margin`; `css_value_parse.cpp` leaves an `html-effect:` url unresolved and `html_ui_load_css_shader()` builds the shader from `paint/css_effects.cpp` (not a file, so a sandboxed page may use it; listed for the web export's shader bake by `html_ui_effect_shader_codes()`). Everything after that is the `-godot-material` layer: the uniforms animate as `-godot-shader-params` do.

## The code editor (task 274)

`editor/html_code_editor.*` is the one editor behaviour of `.html` and `.css` text: `HtmlCodeEditor` (a Node child of the `CodeEdit`) and `HtmlCodeHighlighter` (an `EditorSyntaxHighlighter` that paints `LangDocument` tokens through a colour table read from `text_editor/theme/highlighting/*`, six new `html/*` colours with fallbacks). The script editor gets it through the highlighter registered for `html`, `htm` and `css`; the UI screen's Source view hosts the script editor's `TextEditor` (`editor/html_source_editor.*`, one per file shown, task 404) and attaches the same `HtmlCodeEditor` to its `CodeEdit`: the find bar, Go to Line, zoom, line commands, bookmarks, menus and text editor settings are the script editor's own (`TextEditorBase::EditMenusBase::set_standalone_editor` lets the menus act without a `DocumentEditorContainer`). The editor keeps `get_document()` (the last analysis, made on a worker thread after every change and shifted by a line map while stale) and `get_current_document()` (exactly the text, analysed on the spot when stale); completion, hover and problems (275, 280, 278) read these and listen for `document_changed` rather than analyse again. `language/lang_editing.*` is the pure part: `lang_find_match`, `lang_fold_ranges`, `lang_toggle_comment`, `lang_type_char`, `lang_enter`. `CodeEdit` has an unbound `set_custom_fold_regions` (tagged `// HTML UI`): fold regions from the owner replace the indentation rule. `TextEdit::get_rect_at_line_column()` answers one glyph early past the first column; the overlay checks for that at run time.

## Web-Types and editor data (task 277)

`language/lang_dialect.*` builds the dialect from the engine's own tables: `-godot-*` properties from `css_get_supported_properties()` / `css_property_info()` (so `properties.json`), pseudo-classes and `:-godot-device()` values from the selector tables (`css_get_pseudo_class_names()`, `css_get_device_names()`), `::-godot-*` parts scanned from the UA sheet (`css_get_ua_stylesheet_text()`), `bind:`/`on:`/events from `LangCatalog`, components from `ProjectIndexSnapshot::get_components()`. `lang_web_types.*` writes JetBrains Web-Types and VS Code HTML/CSS custom data (sorted, deterministic JSON); `lang_ide_files.*` writes only changed files and links `package.json`; `lang_cli.*` is `--html-ui-web-types` / `--html-ui-custom-data` / `--html-ui-package-json`; `editor/editor_html_ide_files.*` is the two Project > Tools items and update-on-change (`html_ui/editor/web_types/*`). Contract: nothing in the generated files is a second list of names. A new `-godot-*` property, pseudo-class or part appears with no generator change; only descriptions are hand-written in `LangCatalog`, with a fallback sentence. Standard CSS is not listed (the IDE knows it). Web-Types cannot describe at-rules or media features.

## Button text centring (task 302)

A button's text is centred on the font's line box (ascent plus descent), in Chrome, HtmlView and native Buttons alike, so with a font whose descent is deeper than its letters are tall (Noto Sans) lowercase text sits about 1 px low in all three. To centre letters optically, use asymmetric padding (the theme example sheet's `--button-pad-top` / `--button-pad-bottom`); the Theme mapping carries it as per-side content margins (border plus padding per side). `tests/theme_stylesheet/button_centre.sh` measures native, HtmlView and Chrome side by side.

## Colours in the code (task 276)

`language/lang_colors.{h,cpp}` is the pure part. `lang_find_colors(doc, index)` returns sorted `LangColorSpan` (range, text, colour, notation, variable, property, attribute, sheet, rule, direct) from `LangDocument::get_sheets()` and `get_tree()`, resolving `var()` through `StylesheetVariableIndex::substitute(tokens, file, out, from_rule)` and parsing with `StylesheetVariables::parse_color` (task 261's, no second resolver). `lang_format_color(colour, previous_text)` writes a pick back in the notation it replaces. `lang_find_contrast_problems(doc, colours)` returns `LangDiagnostic` with code `css.low-contrast` (WCAG 2.x, per rule, only when the rule sets both `color` and an opaque background) for task 278 to show. `editor/html_code_colors.*` (`HtmlCodeColors`, an internal child of the CodeEdit made by `HtmlCodeEditor::_attach`) draws end-of-line swatches, owns the "html_colors" gutter and the picker, reads `get_document()` and rebuilds on `document_changed` and on `EditorStylesheetColors`' `changed`. Its variable index is the project's with the document's own variables swapped in and `--theme-*` names added as the synthetic file `!theme.css` (any path wins over it), resolved again only when a signature of the variables, theme text or project generation changes. A pick is one undo step (`begin/end_complex_operation`). Swatches sit at the end of the line because a TextEdit cannot reserve room inside one. Additions to the colour code: `css_color_components()`, `css_color_name_of()`.

## 223 and 296 leftovers

- **Image headers:** `dom/html_image_header.*` reads PNG, JPEG, WebP, BMP, DDS and TGA headers; `ResourceGate::image_data_header_ok` / `image_file_header_ok` refuse an image over `max_image_dimension` before decoding (data: URLs and files, in `html_ui_load_image`; an SVG's root width/height in `svg_load_file`). Refusals are remembered by declared size. No pixel-count limit.
- **Paragraph cache:** paragraphs are held by estimated size (`entry_cost()`: a fixed part and a part per character, 2 MiB of room for those nobody holds, task 526; many views share one); entries keep their fonts alive; `paragraph_font_key()` is a content key (font bytes plus TextServer face settings, memoised, reset on the font's `changed`); `FontResolver::unicode_range_key` is in the signature; an entry whose font key or RIDs changed is dropped, never handed out. `paragraph_cache_stats` / `paragraph_cache_set_enabled` for measurement.
- **Interaction clock:** `HtmlView::interaction_msec()` (the tester's manual clock, else the wall clock) drives the 600 ms click count, typing undo runs, select type-ahead and the validation bubble timeout.
- **Tester capture:** `HtmlUITester::capture_pixel_rect` maps through the viewport's final transform and the view's canvas transform (letterbox safe).
- **@import placement and grammar** (Chrome 159): url, then one layer, one supports(), then media, in that order; an invalid layer name drops the rule; imports only before any rule other than @charset and @layer statements, and an @layer statement after an @import ends the place for imports (`imports_allowed` / `imports_seen` in the parser).
- **`hidden`** hides HTML only: `[hidden]:not(embed):not(svg):not(svg *:not(foreignObject *))`.
- **Sounds:** `(-godot-prefers-reduced-sound)` follows `is_sound_reduced()`. A dialog or popover closed by removing `open`/`popover` or by leaving the document plays its close sound and fires no event, as Chrome (`_sound_close_behind_back`, `_sound_close_if_open` from `notify_subtree_removed`). A view without frames rate-limits sounds on the wall clock (`_ui_sound_request`).
- **Experimental marks:** API that mirrors a web API under the same name and meaning is stable; Godot-specific API added after the stability split is `experimental=""` (HtmlSoundTheme, HtmlGlyphFx, HtmlTextEffect whole; accessibility, format_*, font config, typewriter, canvas/Lottie/video member API and similar members).

## Media leftovers 2 (task 298)

`VideoControls` gained the parts `media-menu-{play,fullscreen,download,mute,speed,pip}`, `media-speed-list`, `media-speed-header` and eight `media-speed-item` (one tag; `_video_of` tells them apart by node). The overflow menu and speed list go in the top layer while open, positioned fixed from the overflow button's rect in `_place_menu()` (from `fit_parts()`, after layout), to Chrome 159's numbers. The volume pill is a `closed` class on its four parts plus `State::volume_hover*` and `volume_focus` (200 ms open delay, 0.3 s ease, kept open after a press); the menu focus highlight is a `.focus` class (`State::focus_part`). Download shows only with `controlslist="download"` and sends `-godot-download`; picture-in-picture shows only with `HtmlView.picture_in_picture_enabled` and sends `enterpictureinpicture`. `layout/image_source.*` has `video_can_play_type()` and `select_video_sources()`; `MediaHost::_sync_video` chooses a `<source>` once (`Video::from_source`, `source_sig`, `current_src`), with `video_set_rate` / `video_get_rate` / `video_get_current_src` (rate through `VideoStreamPlayer.speed_scale`, so audio pitch follows). `ComputedStyle::single_content_image()`, a gradient `BackgroundLayer` in `ContentItem` and `Box::content_image` make an element whose content is one image a replaced box (as Chrome: children hidden, missing file 0x0); `emit_content_gradient()` paints a pseudo-element gradient only with both width and height set; `ComputedStyle::generated_gradient` is a gradient list marker (7/16 em square, rounded to even). `FontDisplay` now owns @font-face loading (`add(family, weight, style, path, ranges, display)`, `tick()`, `wait_all()`, a path-keyed cache; ResourceLoader threaded loads or a WorkerThreadPool task, synchronous without threads); `HtmlView::_fonts_arrived()` dirties only the elements using an arrived family; `update_now()` waits for loads; `font_load_delay` is a debug hold-back only.


A synchronous update (`update_now()`, the minimum-size pass) waits for @font-face loads right after the faces are registered, before its first layout, so the text is shaped once in its own font (lead fix dd327f1c73a; before it every web-font page shaped twice).

## Game UI kit (task 293)

The kit lives in `kits/game_ui/ui_kit`. A style is a `:root` block of about 50 `--ui-*` tokens (`styles/clean|scifi|fantasy.css`, copied into `tokens.css`), and `kit.css` names no colour (a test enforces it). The Theme's entry sheet `ui.css` imports tokens and kit, so native Controls follow the same variables: `Theme.stylesheet` now reads `@import`ed sheets recursively (up to 8 deep, cycle and missing-file warnings, real file and line kept for links and warnings, an imported sheet's `changed` reaches the Theme, imported sheets held in `_theme_imports` meta; media and layer conditions are not applied in the Theme). Page-only declarations (gradient, `clip-path`, transition) sit under `:is(.ui-screen, .ui-hud, .ui-dialogue, dialog) button`, because the Theme's stand-in page is only `html > body` and a `body ...` selector would match it and warn. All settings row controls fill one column and switches are `role=switch` buttons, because spatial navigation scores by centre alignment. `HtmlScreenStack.clear()` queue-frees screens when a SceneTree exists (never memdelete under a handler). `HtmlUITester.get_shown_text()` / `assert_shown_text()` compare what is displayed after translation. The editor embeds the kit with `editor/ui_kit_gen.py` (editor builds only, `ui_kit_data.gen.h`, gitignored) and `UiKitInstaller` (Project > Tools > Add UI Kit..., never overwrites unless asked). Tests: `kits/game_ui/tests/run.sh [--pictures|--update-goldens|--only=]`, `tests/editor_add_kit/run.sh`.

Transitions (293 round 2): the page has no opacity or transform; only `:is(.ui-screen, .ui-dialogue) > *` moves. A backdrop fades in only when its screen arrives and out only when it is popped, so coverage behind the stack never dips (`test_screen_transitions_do_not_flash_the_game_through` samples it every frame). A covered screen's content is at opacity 0; the inert dim is content only. The kit sets `html { -godot-text-rendering: bitmap }`: an MSDF hero title (76 px) was seen to draw as a solid block for one frame when another screen laid out text (unproven; task filed).

Each imported file is parsed on its own (Chrome's rule: `@import` before every other rule; a misplaced one warns under its own file and line and is not imported); `expand_imports()` then blanks every `@import` to spaces as it splices the files' text, so offsets and lines stay each file's own.

## Image atlases (task 295, measured, not built)

Image atlases were measured (task 295): the canvas batcher breaks on each texture change, so box, icon and text stay separate batches on kit pages; an atlas only merges runs of bare images (65 -> 2 draw calls, about 0.05 ms on the web) and saves about 0.5 ms a cold-loaded icon. Not built.

## Completion (task 275)

`language/lang_values.*`: `LangValues::get_property()` gives flags (number, integer, length, percentage, angle, time, flex, resolution, colour, url, string, any identifier, image), keywords, units, functions and a syntax text; `is_valid_value()` and `get_function_units()` ask `css_declaration_is_valid`, so a word the engine ignores is never offered. Candidates are `css_get_keyword_vocabulary()` (every table of `css_keyword_tables.h`, enforced by a test) plus standard words; no per-property keyword list. Probed once per property (about 1 ms) and cached. `language/lang_completion.*`: `lang_complete(doc, offset, snapshot, env, forced)` returns a `LangCompletionResult` (replace and word ranges, items with kind, label, insert, detail, documentation, colour, rank lower-first, and `automatic`). Names come from `ProjectIndexSnapshot` plus the document's own symbols; input actions and files come in `LangCompletionEnvironment`. Pseudo-class/element lists and at-rule names are probed through the selector and CSS parsers. `editor/html_code_completion.*`: `HtmlCodeCompletion`, a child of `HtmlCodeEditor`, answers `code_completion_requested` and its own text-change trigger, reads `get_current_document()` (never analyses again), uses CodeEdit's popup, applies items itself (`: `, `=""`, `()`, then the follow-up list) and draws a card beside the list (`draw_card()` from `_draw_overlay`; `covers()` keeps 276's swatches off it). `CodeEdit::set_code_completion_hooks(word, confirm)` is unbound and tagged `// HTML UI` (inert unless set). New engine functions `css_get_keyword_vocabulary()`, `css_get_named_color_names()`. Tests `[HtmlUI][EditorTools][Completion]`.

## Problems and quick fixes (task 278)

`language/lang_problems.*` decides everything the editor underlines in an .html or .css text and the Alt+Enter fixes for each: a document (and the project index's snapshot, when there is one) in, diagnostics and edits out, so unit tests drive it without a window; `editor/html_code_problems.*` only paints and applies, and `language/lang_quick_fixes.cpp` builds the edits. Severities are error (text that cannot be read), warning (what the engine ignores: unknown or unsupported property, invalid value, unknown variable or at-rule, a missing handler method or @keyframes), note (a class no rule styles) and hint (an unused rule, a property declared twice). Codes (`css.unknown-property`, `html.unterminated-tag`, ...) are stable, because a quick fix keys on the code. Offsets are code points of the file. The editor shows a stale document's problems only off the line being typed in, and analyses on a thread (see "Typing cost" below).

## Hover documentation (task 280)

`language/lang_docs.*` reads its rows from `lang_docs_data.h` (written for this engine, not MDN's text) and from `LangCatalog` for the dialect's names, plus `LangDialect::get_property_facts()` for initial value, inheritance and animation (which `describe_property_facts` uses too). A property of `properties.json` without a row fails `[Hover]`; 44 standard properties the engine ignores have "ignored" rows. `language/lang_hover.*`: `LangHover::at_character` / `at_caret(doc, offset, LangHoverContext{snapshot, variables})` returns a `LangHoverCard` (kind, range, title, syntax, description, facts, support, problem, places, doc_url) with `to_bbcode()` (brackets escaped) and `to_plain()`. The mouse asks about the character (offset+1), the caret about the token it touches. Selector specificity is of the comma part under the pointer. `editor/html_code_hover.*` (`HtmlCodeHover`, a child of `HtmlCodeEditor`) owns the timer (the project's tooltip delay), the non-focus `PopupPanel` (in a `VBoxContainer`; `custom_maximum_size.y` must be -1, 0 clamps the label to no height) and the shortcut `html_ui/quick_documentation` (Ctrl+Q). It stands aside while `HtmlCodeColors::get_hover_tooltip()` is non-empty, reads `get_current_document()` and never analyses again; its variable index is the project's with the open document's variables swapped in.

## Navigation (task 281)

`language/lang_embedded.*` reads string literals: `lang_scan_script_strings` (the call table in `call_specs`: query_selector(_all), matches, closest, get_element_by_id, add/remove/toggle/has_class, set_attribute("class"|"id"), set_style, get_style, get_computed_style, create_element, register_component, load_html_string, add_stylesheet_string, set_theme_override_link, the theme variable getters) and `lang_scan_scene_strings` (ext_resource paths of .html/.css, inline `source` of HtmlDocument/CssStyleSheet sub-resources, `theme_override_links`) return `LangStringUse` with a decoded string and an offset map; `lang_embedded_symbols` turns them into symbols (site `SITE_STRING`) by running selector, HTML and CSS strings through `LangDocument::analyse`, so there is no second reader. A symbol that crosses an escape is dropped (`LangDecodedString::map_range`). `FILE_SCENE` (.tscn, .tres) documents hold only these symbols and are empty unless `lang_scene_has_html_content`; scenes over 8 MB are skipped by `EditorHtmlLanguage`. `language/lang_navigation.*` is the pure part: `lang_find_target`, `lang_find_declarations` (the one under the caret left out), `lang_find_usages`, `lang_find_path_usages`, `lang_resolve_path`, `lang_can_rename_kind`, `lang_plan_rename` (sites with before and after lines; refuses invalid, unchanged, existing and unsupported names; components and paths "rename the file", script members "use the script editor") and `lang_apply_edits`. Editor side: `editor/html_navigation.*` (`HtmlNavigation`, `HtmlUsagesPanel` bottom dock, `HtmlRenameDialog`; a rename writes through `HtmlUIStyleFiles::write_text`, an open buffer patched as one undo, every file checked before any is written) and `editor/html_code_navigation.*` (Ctrl+B/Ctrl+click, Alt+F7, Shift+F6/F2, hover underline, chooser; shortcuts `html_ui/go_to_declaration`, `html_ui/find_usages`, `html_ui/rename`). Places open through `FindInFiles`' `result_selected`. Unsaved buffers are pushed into the index before every query. Tests: `[HtmlUI][Navigation]`, `tests/html_navigation/run.sh`.

## Reformat Code for HTML and CSS (task 283)

`language/lang_format.{h,cpp}`: `lang_format(doc, options, line_ranges)` returns the formatted text from the document's `HtmlSourceTree` and the CSS tokens of each region (no second parser). It is pure and thread-safe, changes only white space (and hex case when asked), and checks before returning that the text with white space stripped is unchanged, else refuses; it refuses with a line number on unterminated tags, comments, strings or attribute values, stray end tags and unbalanced CSS braces. Preformatted elements, `<script>` text, style attributes, `{{ }}`, `bind:`, `on:`, component tags and `-godot-` properties are kept; white space is added only between two non-text items in a block container, never in a page that sets `display: inline*`/`contents`, and elements holding text are left alone in a page that uses `white-space: pre*`/`break-spaces`. `LangFormatResult::map_offset()` maps the caret by token anchors. Options come from `lang_format_options_for_path()` (editor settings `text_editor/behavior/formatting/html_*`/`css_*`, then `.editorconfig` from the file's folder up). `HtmlCodeEditor::reformat_code()` is the editor entry (one undo, only the differing middle replaced); the CodeEdit meta `reformat_code` is how `TextEditor` (Ctrl+Alt+L, Edit > Reformat Code, `reformat_code_on_save`) runs it. `--html-format` (`lang_cli.*`, wired in `main/main.cpp`) is the command line, with `--check`/`--diff`. A formatter change runs the `[Format]` corpus tests: idempotent over every parity fixture, example and UA sheet, and the same layout dump before and after on the parity fixtures.

## Emmet and live templates (task 284)

`language/lang_emmet.*` expands Emmet abbreviations, written from the syntax docs.emmet.io documents (none of Emmet's source or tests is used): HTML child, sibling, climb, multiply, groups, id, class, attributes, text, `$` numbering with `@` offsets, implicit tags, lorem; CSS property abbreviations with values, matched fuzzily against the engine's own properties. A bare word is an abbreviation only when it names a tag, snippet or component, so ordinary text is never taken for one. `language/lang_snippet.*` is the expansion: text with fields (the first range is typed into, the others mirror it) and an exit place, re-indented for the line it lands on; live templates are abbreviations with `$VAR$` fields, `$END$` and `$SELECTION$`. Both are pure. `editor/html_code_snippets.*` (a child of HtmlCodeEditor) inserts an expansion and steps its fields with Tab, Shift+Tab, Enter and Escape, keeping each field's range through the edits made in it; completion offers the items and calls `insert()`. Wrap with Abbreviation puts the selection where `$#` is, else in the innermost last element, one per line for a bare `*`.

## Typing cost in a large page (integration of 275 to 286)

Completion never analyses a stale document on the main thread when analyses have been slow (the least of the last 8 times is over 10 ms): it starts the threaded analysis and re-runs the request on `document_changed`, dropped if the caret has changed line; a cheap page is analysed privately without adopting the result, so the list still answers within the key. The editor starts its own analysis one deferred hop after a text change, so the thread can never finish inside the key's flush. Colour swatch rebuilds over 1.5 ms are debounced by 150 ms. The problems test's 3000-line page costs 5.5 to 6.8 ms a key against an 8 ms budget (it was 36 to 45 ms).

## Structure, breadcrumbs and go to symbol (task 285)

`language/lang_structure.*` is the pure part: it reads `LangDocument::get_outline()` and the project index's symbols and parses nothing again. `lang_outline_innermost(outline, offset, skip_declarations)` gives the deepest item at an offset, `lang_outline_chain` its ancestors, `lang_breadcrumb_items` the trail (custom properties and script members left out), `lang_crumb_text(item, max)` one clean line cut with an ellipsis. `lang_outline_rows(outline, filter)` gives rows with depth; a filter keeps matches and their ancestors (`matched = false`). `lang_outline_signature` hashes kind, name and nesting: equal signatures mean no panel rebuild. `lang_fuzzy_match` is the one fuzzy matcher (in order, case-insensitive, word starts and runs score). `lang_collect_goto_entries`, `lang_collect_file_entries` and `lang_goto_search` serve go to symbol and go to file.

Editor side: `DocumentOutlineProvider` (`editor/script/script_editor_base.h`) is the hook a text editor's child node uses to give the script editor's outline panel rows (`get_outline_signature`, `get_outline_rows`, `get_outline_caret_entry`, `go_to_outline_entry`); `ScriptEditorBase::get_outline_provider()` finds it and `DocumentOutline` listens through `add_listener`. The script editor knows nothing of html_ui. `HtmlOutlineProvider` serves .html and .css; `HtmlBreadcrumbs`/`HtmlBreadcrumbBar` put the trail under any CodeEdit whose parent is a vertical BoxContainer; `HtmlGoToDialog`/`HtmlGoTo` are go to symbol (`html_ui/go_to_symbol`, Ctrl+Alt+Shift+N) and go to file (`html_ui/go_to_file`, Ctrl+Alt+Shift+O; Quick Open lists only files with a UID, which these text files lack). Large pages rebuild the panel after 0.5 s of quiet (over 1,500 rows), the row follows the caret after 80 ms. Tests: `[HtmlUI][Structure]`.

## Language server (task 286)

`language/lang_server.*` is the LSP 3.17 front of the language service (`--html-language-server`, stdio, Content-Length framing). `LangServer::handle_message()` takes decoded JSON-RPC and `flush()` analyses and publishes once per batch (the stdio transport reads on its own thread and hands over whole batches, so a burst of keystrokes costs one analysis and one publish). Buffers are analysed lazily by whichever request or flush needs them first; `publish_pending` makes sure diagnostics are sent even when a request analysed first. Features plug in at one function each: `_completion` (275), `_hover` (280), `_formatting` (283) and the rename kinds in `_is_renamable` (281). Positions are converted to UTF-16 at the edge (`LineIndex::utf16_column`, `offset_from_utf16`). The index root comes from rootUri/workspaceFolders; open buffers override disk; it opens no window, loads no scene and writes no editor settings. Tests: `[HtmlUI][LanguageServer]` and `webgpu_tests/html_language_server/run.sh`. The Rider plugin is the separate repo `../godot-html-rider` (sandbox/run.sh is its test).

Language service contract fix: `emit_tokens` for a `style=""` sheet looks only at its own tokens, so analysis is linear in the number of style attributes (a 3,000-line page with a style per row: 850 ms to 65 ms).

## Media leftovers 3 (task 311)

`Gradient::radial_size` defaults to AUTO: the parser used to set it only inside a configuration part, so `radial-gradient(#ff0, #c00)` was a 0x0 ellipse painted as its last stop. The video overflow menu's open animation is Chrome 159's, in `ua_media.css`: the menu has `@starting-style` plus a transform (scale from its bottom right, 0.3 s ease-out) and opacity (0.2 s linear) transition; the entries have a closed base state with `transition: none` (a 0 s transition with a delay still runs, which held closing entries visible) and an open state `.show.in`; `.a0` marks the last shown entry (fades alone, 0.4 s ease-in, 100 ms delay); per-entry `transition-delay` (100 + 50 N ms) is inline style written by `VideoControls::_refresh` when the menu signature changes. The speed list has no animation; closing is instant. Tests that press a menu entry must advance the view's manual clock about 1 s after opening, as the menu is scaled to 0 at first and hit testing respects the transform. Playback speed still changes pitch (`VideoStreamPlayer` resamples; keeping it needs a time-stretcher in the player, outside html_ui). `video_menu_anim` is a timing-sensitive pixel fixture judged in its region only.

## 223 and 296 leftovers 2 (task 312)

Image headers: `dom/html_image_header.*` also reads Radiance HDR, OpenEXR (dataWindow) and KTX 1/2. `Limits::max_image_pixels` (32 Mpx, 8192x4096; project setting `html_ui/limits/max_image_pixels`, `HtmlView.max_image_pixels`, 0 = none) is checked in `ResourceGate::image_size_ok(path, w, h, check_pixels = true)` beside `max_image_dimension`; a vector image passes `check_pixels = false`. HtmlView3D's double click uses `view->interaction_msec()` (400 ms, 8 px) and forgets a press once it made a double click.

hidden=until-found: `[hidden=until-found i]` is `content-visibility: hidden` in the UA sheet (other hidden values stay `display: none`). `content-visibility: hidden` size-contains the box on both axes (`ComputedStyle::size_contained_axes()`), its inline-block baseline is the bottom margin edge (container-type: size keeps Chrome's other rule), hit tests and focus do not enter it; its contents are still laid out, only not painted. `HtmlView::_reveal_ancestors()` runs from a fragment link click: nearest ancestor first, a bubbling non-cancelable `beforematch` with the attribute still set, then the attribute is removed. Since task 324 (below) the contents are not laid out either, and `<details>` is revealed too. Parity dump convention: the layout dump and the Chrome dump stop at a `content-visibility: hidden` element (no text, no descendants).

Misplaced @import: the parser still drops it (as Chrome), but `SheetPass::mark_dropped` marks its file as a path use, the problem list shows the parser's error at its line (css.syntax), and Alt+Enter offers "Move @import to the top of the sheet".

Experimental marks, the rule (task 652 promoted the sandbox and its limits, focus, screens, the tester, find in page and the typewriter): API that mirrors a web API in name and meaning is stable; a plain reader or seek whose shape is fixed by what it reads is stable; Godot-specific API stays `experimental=""` while its shape may move. Removed by 312: HtmlElement `get_current_frame`, `get_frame_count`, `get_frame_rate`, `set_current_frame`, `get_frame_view`, `get_transformed_bounding_rect`; HtmlView `get_env_variable`, `set_env_variable`, `color_scheme`, `contrast`, `reduced_motion`, `forced_colors` and their enums. Still experimental: canvas access (a 2D context would reshape it), Lottie segments/markers/progress, `get_video_player` (internal node), the sound API, the accessibility tree/audit/announce and colour vision, debug and tooling members, font/hyphenation configuration, `format_*`.

## MSDF twins live as long as their face (task 313)

Painted canvas items name an MSDF twin's glyph pages by RID and are not redrawn when another view registers its @font-face rules, so `FontResolver::clear_font_faces()` never frees the twin of a live face: it prunes only twins whose source font is gone (`clear_font_faces(true)`, used at shutdown and by tests, releases them all), and `msdf_twin()` stores no "no twin" entries. Freeing them used to draw the UI kit's 76 px hero title as a solid block of its colour for two frames when Settings opened over the main menu (the renderer draws a freed texture as white). The kit now leaves text rendering on Auto. Tests: `[HtmlUI][TextRendering]` "registering fonts again keeps the twins", and the kit's `test_picture_a_title_is_never_a_solid_block_while_a_screen_opens_over_it`.

## A view that registers the same @font-face rules keeps the resolved fonts (task 505)

`FontResolver`'s face table is global and every view starts it over (`clear_font_faces()`) before it registers its rules. The clear used to empty `cache`, `fast_cache`, the twin RIDs, `system_family_exists` and the font metrics cache whenever any face was registered, so each new view of a themed page (Tuckr's ghosts: two elements, made every 100 ms) made every view resolve its fonts again, which asks fontconfig for each generic family (7.5 ms a ghost), and a long-lived view that laid out next made new font objects and kept the old ones alive (task 509: about 4 objects and 1 MB per ghost). Now `clear_font_faces()` sets the registered list aside (`State::held`, by font instance id so it keeps no face alive) and puts the clear off: a `register_font_face()` that repeats the next entry costs nothing, and the first that differs, or the first read of the resolver (`state()`; the registration functions and the font-display block counters use `state_raw()`) with entries left over, does the clear (`end_holding()`). `clear_font_faces(true)` and a table over 1,024 entries still start over at once. Tests: `[HtmlUI][FontFaces]`.

## A bind:if on a bind:for row's root keeps its row (task 507)

A hidden `bind:if` element is out of the tree (its parent is `INVALID_NODE`) and a comment placeholder stands in its place (`IfState::anchor`). `_apply_for()` keeps an old row only if every node it recorded is still under the list's parent, so a row whose root `bind:if` was false looked dead: it was destroyed and made again at every flush (Tuckr's cookbook: 16 rows a money change, 47 a page turn). `ViewBindings::_placed()` now names the placeholder for such a node, and the alive check, the end-of-list reference, the moves and the insert reference use it, so the placeholder moves with its row and the row is kept. Tests: `[HtmlUI][Binding]` "a bind:if on the root of a bind:for row keeps its row while hidden".

## Virtual lists: bind:virtual (task 631)

`bind:virtual="48px"` (with `bind:overscan="4"`) beside `bind:for` makes `ViewBindings::_apply_for_virtual()` build only the window of rows the scrollport of the template's parent shows, plus the overscan. `ForState` holds the row height, the window (`first`, `rows`), the item count and two spacer `div`s (`data-virtual-spacer`, `aria-hidden`, their heights set with `set_inline_property`) that stand for the rows before and after it, so the container's scroll size is the whole list's. Items are read by index (`Variant::get_indexed`) from an Array or packed array, or counted (an int): nothing is read for the rest. Keys are worked out for the window only. A row whose key leaves the window is a spare: it is rebound to an item that has no row (scope `item` and `index` changed, the bindings in `item_users` and `index_users` marked, `rows_recycled` counted) and moved with the same longest-increasing-run placement as a plain list; a row that holds the focus is destroyed instead. What follows the scroll: `HtmlView::_mark_scrolled_box()` calls `ViewBindings::virtual_scrolled()` for a container in `Rare::virtual_lists` (made on first use, container node to binding id), which marks the list when the window for the new offset differs from the one asked for; `after_layout()` does the same after every layout (a first build, a resize, a clamped offset) and returns true, so the update runs once more before the frame is drawn. The scroll offset is read from `scroll_positions` and the scrollport height from the last layout (the view's height before there is one, and never more than the view's, or four times it after a layout, with a warning for a container that tall: a `height: auto` container). The window is `floor(scroll / h) - overscan` to `floor(scroll / h) + ceil(port / h) + 1 + overscan`: the same count at every offset, so a one-row scroll recycles one row and creates or destroys none. `_mark_path()` finds the row for item `i` at `rows[i - first]` and wakes nothing for an item with no row. Screen readers: `get_virtual_position()` and `get_virtual_count()` give the accessibility builder the real `list_index` and `list_count`. Script API: `HtmlElement.scroll_to_index()`, `get_virtual_range()`, `get_virtual_row()` (on the container). Not done: rows of different heights (`HtmlUI` pending note 631 says how), a grid of rows, `bind:move` and `bind:leave` on a virtual list.

## A dirty node outside the document does not make the layout a full one (task 525)

A row made with a hidden `bind:if` inside it (Tuckr's cookbook: a page turn makes 12 meal rows, each with `bind:if` spans and `<img>`s) leaves those elements out of the tree with their dirty bits set. `layout_incremental()` walked each dirty node up to the nearest box owner, found `INVALID_NODE` as the parent of the detached element, and gave up, so every such change was a full layout (520 us of 1.2 ms for a page turn, 173 blocks). Nodes the document does not reach (`in_document()`: the chain of parents does not end at node 0) are now skipped in both dirty loops: they have no box, and a node taken out of the tree has its old boxes found through its former parent's `DIRTY_CHILD_LIST`. A page turn is now one region layout (57 blocks, 228 us). Test: `[HtmlUI][Binding]` "new rows with a hidden bind:if inside do not make the next layout a full one" (fails without the skip: 4 full layouts, 0 incremental).

## A hidden view does no update of its own (task 506)

`HtmlView::_frame()` runs from `NOTIFICATION_INTERNAL_PROCESS` whether or not the view is shown, and its `_update(false)` starts with `bindings.flush()`. A view that is in the tree but not `is_visible_in_tree()` (Tuckr's closed cookbook, kept in the scene and hidden) therefore flushed its bindings, rebuilt rows and laid out at every `gm.changed`, although nothing of it was drawn. Now `_frame()` skips `bindings.tick()` and `_update(false)` for such a view; the dirtiness stays (the DOM version, `update_queued`, binding marks), and `NOTIFICATION_VISIBILITY_CHANGED` (which forces a paint and queues an update) makes the first visible frame catch up. `update_now()` and `_update_if_pending()` are not gated, so a script that asks gets the current page. The animation clock (`anim_time`) keeps advancing so a CSS animation is where it should be when the view is shown; only `style_engine.animate()` waits. Media, fonts, image polling, forms, pointers and the other small ticks still run. A view outside the tree (tests, `_process_frame_for_test()`) is never "hidden". Tests: `[HtmlUI][Binding][SceneTree]` "a view in the tree that is hidden flushes no bindings".

## Stylesheet links (task 264)

`theme/stylesheet_links.{h,cpp}` is the pure part: `LinkKind` and `kind_for_property()` from a property's hints, `fit_tokens()`/`fit_text()` for what fits and its conversions (1em = 1rem = 16 px, 1pt = 1.333 px; other font- or viewport-relative units refused), `list_candidates()` for the picker, and the link store and follower. A link is `property path -> expression` (`var(--name)` or `font-face("Family")`) in the object's metadata `_stylesheet_links`, saved with the resource; the property keeps its last value in the file, so a project without the module or the sheet loads that value. `Object::meta_changed_hook` registers an object when `_stylesheet_links` is set; a deferred apply runs after load; the variable is looked up in the themes in scope (own, ancestors, Window, project theme), each watched, and `Theme::changed` re-applies all links once per frame. `Theme::get_stylesheet_variable_text` keeps each variable's CSS text, since the float value cannot tell `4` from `4px`. `StylesheetFileScan::font_faces` and `StylesheetVariables::scan_font_faces` extend 261's scan. The editor side is `editor/stylesheet_link_editor.{h,cpp}` through `EditorInspector::property_editor_decorator`, with `StylesheetLinks::Fallback` giving the follower the editor's project index (a sheet no Theme uses is followed in the editor only). Contract: the property keeps its value, a missing variable never clears it, and a candidate is listed only if `fit_tokens` accepts its substituted value. 262's Control override links changed to match: unlink keeps the value, the linked value is saved with the scene, a missing variable leaves it alone. Traps: a pick must not free its own list synchronously (crash); a Control override's theme change re-enters `_update`, so the link button needs a guard. Tests: `*StylesheetLinks*`, `tests/stylesheet_links/run.sh`.

## Runtime style variables (task 265)

`Theme::stylesheet_variable_overrides` (per Theme, not saved, kept over a sheet reload) and `ThemeDB::style_variables` (project-wide). `Theme::_apply_stylesheet` passes `StylesheetResult::variable_overrides` to the resolver: `ThemeStylesheet::resolve` appends `:root { --n: v !important }` to the sheet text, and `Resolver::run` keeps only the last declaration of an overridden name in the scan (the index prefers a same-rule declaration). Every Theme with a stylesheet is in a static, mutex-guarded registry, and `ThemeDB::set_style_variable` re-applies them all. `ThemeDB::find_style_variable` returns the nearest Theme in scope (Control, Window, then the project theme) that has the name, its own override beating the project-wide value beating its sheet, else the project-wide store; `StylesheetLinks` resolves scope through it (one mechanism, 264's). `ThemeDB::style_link_hooks` is filled by `StylesheetLinks::install`; without html_ui, `link_property` errors. Property paths resolve through `PathTarget` (sub-resources, one vector component). Changes emit `style_variable_changed(name, theme)` once per variable (derived ones too), after themes, links and views took the value; links re-apply immediately from it. `HtmlView::_sync_theme_variables` makes two sheets: a user-agent `:root` of the Theme sheet's values for the names the page mentions, and an author sheet (order 1<<30) of runtime values with `!important` (beats the page's `:root`, not an element that redeclares the name); the view listens while in the tree, `style_variables_used`/`style_variables_pending` gate the rebuild. A change re-reads each Theme's sheet (about a load's cost). Tests: `*StyleVariables*`, `tests/style_variables/run.sh` (project and exported pack).

## Theme variants and root font scale (task 266)

Added to "Theme from a style sheet". `Resolver::run` takes `variant`, `color_scheme` (-1/0/1), `contrast` (-1/0/1/2) and `root_font_scale` on `Theme::StylesheetResult` and gives `variants`. The stand-in `html` carries `data-theme=<variant>`, and the engine runs with a `MediaEnvironment` (prefers_dark, prefers_contrast, `text_scale = root_font_scale`), so `@media (prefers-color-scheme/contrast)` and `[data-theme]` blocks work in a Theme sheet. `_is_theme_selector` admits contexts made only of html/body/:root/[data-theme] and classes on those. `apply_variables` reads the root's computed custom properties first; `conditional_vars` (declared only in variant rules) are dropped when not computed on the root; otherwise the 261 index answers. `_rem_px()` is 16 times the resolve's scale (a thread_local set by `run()`; outside a resolve it reads ThemeDB). `Theme::_apply_stylesheet` compares variable values as well as texts, so `1rem` announces at a new scale, and sets a linked default font size (fallback times scale) when the sheet gives no root size. Scale clamps to 0.25-4 and scales `1rem` and every font size (px too, as text zoom) and rem lengths; other px lengths, themes without a sheet and the editor's own UI do not scale. ThemeDB: `theme_variant`, `follow_os_color_scheme`, `root_font_scale`, `parse_theme_variant`, `get_effective_theme_variant_info()` (a named variant with no scheme word is light), the `gui/theme/*` settings (read before the project theme loads), the display-server system-theme callback (Linux X11/Wayland portal, Windows, macOS, Android; nothing on web, iOS, headless; the editor never follows the OS), `os_dark_mode_reader` as the test seam. A change re-resolves every sheeted Theme, fires `theme_variant_changed`, then `style_variable_changed` per moved variable (265's path), runtime `set_style_variable` values still winning. HtmlView: `_sync_theme_variant_attribute` (restores the author's data-theme), `_apply_accessibility_environment` order view, variant, project setting, OS; `text_scale *= root_font_scale`. Editor: `ThemeVariantPreview` (Project > Tools > Preview Theme Variant, connections deferred because EditorNode's signals do not exist during its constructor), remembered in project metadata; EditorNode's `scene_pre_save`/`scene_post_save` make a save use the project's variant and scale, so previewed values are never written. Tests: `test_html_ui_theme_variants.h`, `tests/theme_variants/run.sh` (`MUTATE=1`, `SHOTS`, `VIDEO`, `EDITOR_SHOTS`, `EDITOR_VIDEO`).

## Theme to a style sheet (task 267)

`editor/theme_to_stylesheet.{h,cpp}` (editor builds only) is the exporter, `ThemeToStylesheet::convert(theme, css_path)`, the inverse of "Theme from a style sheet". An `Item` is `ROUTE_RULE` when the default theme has that name and kind for the type, `ROUTE_VAR` (a `:root` custom property) otherwise, `ROUTE_SKIP` when nothing can spell it. A `Family` is a type and its variations (a variation's stand-in element matches the type's rules too). Each family is written in a tier and read back with the real importer (`ThemeStylesheet::resolve_text`): tier 0 state rules with `apply_delta` (a declaration is dropped when `effective_before` gives the same value from the rules below and `category_remains` finds the importer another declaration of its kind), 1 the same in full, 2 one `Type[item="name"]` rule per item, 3 StyleBoxes as resources. A family whose items fail `items_equal`/`_resource_equal` moves up a tier; the last round's differences are `Result::unsupported` (and `/* Not kept */` comments), what was done another way `Result::notes`. Equality is by effect (an unset content margin reads back as the border width, a shared StyleBox as two copies, a font's glyph cache is not compared). Resources that are not files go to `<sheet>_assets/` (`.res` for Texture2D, AudioStream, FontFile; `.tres` otherwise). `:root { --godot-default-base-scale }` becomes a linked `default_base_scale`. Repeated colours (3+ uses) become `:root` variables named by role. `HtmlUIThemeStylesheetExport` (self-freeing node with the save and result dialogs) is started by `HtmlUIThemeStylesheetContextMenu` (FileSystem and Create) and a button in `ThemeEditor`; the command line is `ThemeToStylesheet::run_cli` from `Main::start()`. The default theme round-trips 799/799 items. Tests: `test_html_ui_theme_to_stylesheet.h`, `tests/theme_export/run.sh` (editor under Xvfb: the actions, CLI output byte for byte, a default-theme scene pixel-identical to its starter sheet's).

`editor/scene_to_html.{h,cpp}` (editor builds only) is `HtmlSceneConverter`, a scene of Controls turned into a page, a style sheet, a script stub and a theme sheet (task 663). `convert(scene, folder, options)` instantiates the `PackedScene` without a tree (no script runs), walks it with `Converter::emit` and writes `<name>.html`, `.css` (one `#id` rule per node: anchors and offsets are `calc()` of the parent, `Flowing` says what the parent is: absolute, flex box, wrap, grid, one-cell stack, center, scroll), `.gd` (a `HtmlView` subclass with a method per connected signal; `event_of` maps the signals) and `_theme.css`. The theme: the root's `theme`, the project's and the default theme are flattened into one `Theme` for the types the scene uses (`flatten_type`, the lookup order of the engine), a node's `theme_override_*` items and `theme_type_variation` become type variations (`<id>_style`), `ThemeToStylesheet::convert` writes it and `theme_sheet_to_page_css` turns its `Type[item="hover"]` rules into `.Type:hover` ones (`item_states`) because a page has no items; the elements carry `class="<GodotType>"`. A node without a mapping is a comment and a line in `Result::unsupported`. `bbcode_to_html` is the RichTextLabel part. The editor side (`scene_to_html_editor.{h,cpp}`: FileSystem menu "Convert to HTML UI...") is a plugin of its own, and `--scene-to-html <scene> <folder>` is `run_cli`. Tests: `test_html_ui_scene_to_html.h` (output text, and the page's boxes against the engine's layout at 800x600 within 2 px).

## Multi-column fragmentation, level 2, deep subgrid, grid-lanes (task 234)

Replaces "Flex, grid, table and nested multicol containers are not fragmented (they move whole)": a multicol container cuts flex and grid containers and tables by bands (`MulticolState::collect_bands()`: items that overlap in the block direction, a grid row, flex line or table row; a cut may fall between bands, or through a band only where every item it passes allows it, between its lines or in the space it is stretched into past its content; a row group ends with its last row; the border-spacing after the last row takes no room; a `thead` is not repeated, as Chrome 159). Only nested multicol containers and scroll containers are atomic. `MulticolState::arrange()` decides the columns of one set, including Multicol 2's `column-height` rows (separated by `row-gap`, only the last balanced, `column-wrap: nowrap` overflowing sideways, rules per row; `column-rule-break` parsed only). Subgrid items size the root's tracks at any depth (`layout/grid_layout.cpp`); `grid-template: <areas> subgrid / ...` is invalid as in Chrome. Masonry is `GridLayout::run_masonry()`, reached from `grid-template-rows: masonry` and from `display: grid-lanes` (`ComputedStyle::display_grid_lanes`, which keeps `display` as grid or inline-grid; Chrome 159 has it only behind its experimental flag). `flow-tolerance` (alias `item-tolerance`, normal = 1em); within tolerance an item takes the first lane after the previous item's lane (Chrome's flagged build), not the earliest lane. `grid-lanes-direction` parsed; `row` falls back to a plain grid. Cost: a cold multicol layout is 1.01-1.05x one column (`[HtmlUI][Multicol][Perf]`, `HTML_UI_PERF=1`); an edit inside columns re-lays the whole container (13.3 ms vs 0.15 ms on 300 paragraphs) because the layout cache is off inside a multicol, `place()` moving boxes after layout.

## Live preview and picking (task 279)

`editor/html_preview_map.*` (pure, reads a `LangDocument`) and `editor/html_ui_live_preview.cpp` (the `HtmlUIEditor` half). `PreviewMap::at_offset(doc, offset)` gives the element (an `HtmlSourceTree` node) or the style rule (`PreviewRule`: `own_selector`, `selector` composed with the rules it is nested in, `query` for asking the page, `selector_range`, `rule_range`) at a text offset: a rule wins in `<style>` and `.css`; `style=""`, bindings, handlers and `{{ }}` give their element; a caret right after a start tag is in that element. `matching_query()` strips pseudo-elements and pointer, focus and navigation pseudo-classes. `find_rule(doc, selector, line)` finds a rule of the text from the page's report, nearest the line. `pick_rule(entries)` picks which declaration of `HtmlElement.get_matched_declarations()` shows its rule: not overridden first, then most specific, never inline or user agent. `pages_using_stylesheet` / `pages_using_component` read links and tag usage from documents (not `@import`). The UI screen has no layout logic of its own since task 733: Source and the cascade are two docks of Godot's bottom panel (`html_ui_bottom_docks.h`), the page is the whole screen under the toolbar, and the sizes and what is remembered are the dock system's (`PreviewLayout` and the `html_ui/panels_width` metadata are gone).

Contract: the UI screen holds one Source file, `code_path`: the page, or (`CODE_STYLESHEET`) a style sheet while `path` names the page shown. The preview never analyses text: it adopts `HtmlCodeEditor::get_document()` and its tree when `is_document_current()`. A page previews from the buffer; a sheet is written to its file and the page reloaded. Reloads are debounced by 1.5 times the last reload cost (80 ms to 1.2 s); the DOM list rebuilds only when the element structure changes; autosave after 1 s idle. `HtmlUIEditor::get_preview_state()` is bound for tests (`tests/html_ui_live_preview/run.sh`).

## Counter styles past the spec ranges, list-style-image, marker accessibility (task 242)

Chinese, Korean, Armenian and Hebrew counter styles are built in code (`SYS_CHINESE`, `SYS_KOREAN`, `SYS_ARMENIAN`, `SYS_HEBREW` in `style/css_counter_style.*`), modelled on Chrome 159 and checked against 41,000 of its strings (`tests/counter_style/chrome_markers.mjs`, 71 values a style): Chinese to 10^16 with 万/萬, 亿/億, 兆 groups and Chrome's 零 rule; Korean groups spaced, no zeros, informal styles dropping 一 (110000 is 十萬); Armenian to 99,999,999 (ten-thousands with U+0302); Hebrew 0 (אפס) to 999,999 (thousands with a geresh). `currentcolor` is computationally independent for `@property`/`register_property` (`<color>`, `*`, unions, system colours, `light-dark()`); a colour function reading it is kept as written and resolved where used (Chrome also reserialises it; we do not). list-style-image: a failed image keeps the type's marker with the image marker's inside spacing (0 before, 7 px after); a gradient marker is half the font's rounded ascent square (`LayoutListMarkerImage::DefaultSize`), replacing "7/16 em rounded to even". Each list item exposes its marker in the accessibility tree (`add_marker()` in `view/html_accessibility.cpp`, `A11yNode::is_marker` key 3, `ROLE_STATIC_TEXT` with `aria_role` "listmarker", no server enum added), named with the marker text as Chrome, or with `CounterStyles::spoken_text()` (`Box::marker_announce`) when `speak-as` is not auto (Chrome ignores speak-as: a deliberate difference). Emoji markers already take the colour face through the 244 fallback chain. Known: `list-style: square` draws a 12 px fallback glyph where Chrome draws a 5 px shape.

## Anchor leftovers: anchor-scope, anchors-visible, vertical writing modes, base-select (task 232)

Added to "Top layer, popovers and anchor positioning". `FlowCtx::lookup_anchor` and `anchor_scope_of` (`anchor_layout.cpp`) are the one anchor lookup, as Chrome 159: the last candidate in tree order that is not inside the box, is inside its containing block, shares the nearest scoping element for the name (`ComputedStyle::anchor_scope_all`, `anchor_scope_names`; the scoper is in its own scope), and is not absolutely positioned after the box (in-flow anchors after it are fine). `AnchorSession::used` lists the anchors a box is positioned by (inset `anchor()` plus a `position-area`'s default anchor; bare `position-anchor` and `anchor-size()` do not count); `layout_anchored_box` hides for `anchors-visible` only when all of them are clipped along their containing-block chain (a zero-area anchor on the edge is in view). `WritingDir::of(style)` gives `vertical`, `block_start_hi`, `inline_start_hi`; `start_is_hi(horizontal)` is the side test everything uses (position-area cells, `anchor()` start/end/self-*/percentages, `anchor-size()` logical sizes, justify/align mapping, try tactics including `flip-start`, `most-*-size`). `PositionArea` is `kind` (`PHYSICAL`, `BLOCK_INLINE`, `SELF_BLOCK_INLINE`) plus `x_*`/`y_*` cells and `*_start_based` flags; mixing families is invalid and `x-self-*`/`y-self-*` are rejected, as Chrome 159. `AnchorSession::resolve_area` makes physical cells; `to_logical` is for tactics; `flip_style` works from a `FlipCtx`. Anchored boxes are laid out in the page frame: `FlowCtx::seat_in_page_frame` gives the box its physical style and makes it a flow root when its own mode is vertical; a vertical root maps the page first; `reposition_anchored` wraps the pass in `assign_frames()`/`restore_frames()`; `Box::static_corner_x/y` = 2 puts the static position at the box's far edge. Differences left: tactics use the containing block's writing mode (Chrome the box's own); a box larger than its cell is snapped to the cell start (Chrome aligns it unsafely). Viewport overflow: `HtmlView::_scroller_node` lets the body stand for the document only in quirks mode (standards `body.scrollTop` is the body box's). `appearance: base-select` follows Chrome's UA sheet (padding `0.25em 0.5em`, `min-height: 24px`, `font: inherit`, `gap: 0.5em`, the author's button `display: contents`, sized by the selected option, a CSS-shape down triangle); `-godot-native` text part and picker rules are `-godot-native-auto` only.

## Accessibility leftovers: speech, aria-owns/current/orientation, text fields, forced-colour rings (task 218)

Added to the Accessibility section. Speech: AccessKit's AT-SPI adapter raises `object:announcement` only when a live node appears with a name or changes it, and a static text's name is its value; so announcements and live-region changes are made into short-lived live `ROLE_STATIC_TEXT` elements with their value set (`Accessibility::push_speech` inside the update, `release_speech` after 1.5 s outside it, so the same text twice is spoken twice); `Window::accessibility_announcement` now sets the value too. The `A11ySink` gains `speak`, `create_text_line`, `push_text`. Text fields: `FormControls::get_text_access` gives the lines, `Accessibility::sync_text` makes per-line text elements outside the update, `push_pending` sends transform and selection (every field has a selection: AccessKit offers no Text interface without one); soft wraps appear as newlines, as in TextEdit; contenteditable has none (no editing engine). Model fields `current`, `orientation`, `text_*`; `aria-orientation` only for Chrome's roles with its defaults (`update_set_list_orientation`); `aria-current` through a new non-pure, unbound `AccessibilityServer::update_set_current` (`AccessibilityCurrent`; only AccessKit's Windows adapter reads it). `aria-owns` is resolved in `AccessibilityBuilder::scan_owns` and `walk(..., p_as_owned)`: owned elements follow the owner's own children in attribute order, first owner wins, cycles and hidden owners own nothing. Forced colours draw every outline in Highlight; outlines on inline boxes are painted (`emit_outline`, they never were); the UA ring is `:focus-visible { outline-offset: -1px }`, `a[href]:focus-visible { outline-offset: 0 }`. The audit's target size uses a `hit_extent` map from the layout boxes (pseudo-elements and overflowing non-target content count unless clipped, hidden or `pointer-events: none`). Harnesses: `tests/accessibility_atspi/run.sh` (Orca 46 and an AT-SPI listener on a private bus, speech to the silent sink, needs `xdotool` and an AccessKit build; `--selftest`), `tests/pixel/ring_run.sh`.

## Styles and Computed panes, leftovers (task 243)

Added to "Picker and Styles pane (task 230)". `StyleEngine::get_matched_rules()` / `MatchedRule {sheet, rule_index, specificity, origin, declaration_count}` lists every matching rule, empty ones included (kept in `Impl::empty_sets`/`empty_selectors`, outside the cascade index). `HtmlElement.get_matched_declarations()` may return `rule_only: true` entries (a rule with no declaration, or a style attribute holding none), so an emptied or all-disabled rule stays in the pane; `element.style` is always listed. `get_inherited_declarations()` sections carry `source` and `inline_value`, so an ancestor's style attribute is editable from its "Inherited from" section (only inheritable properties listed); `StyleModel` inline rules carry `element_offset` and `owner_node` (the debugger tab sends the live edit to the ancestor's node). `get_sheet_list()` entries carry `text` (sheets up to 256 KB): the file is the source of truth; the debugger tab's `_style_op` compares the game's copy with the file's before an edit, saves to the file, hands the game the file's text with the edit and says so, and undo gives each side back exactly what it had. Game-side edits to a `<link>` sheet are reverted when the view rebuilds its sheets (it reloads from the file). Computed tab: pure `editor/computed_model.*` and `editor/html_ui_computed_pane.*` (signal `rule_requested(rule_key, file, line)`, `HtmlUIStylesPane::reveal_rule(key)`), shared by the UI tab and the debugger tab; a filter and Show all (hidden by default: properties at their initial value that nothing sets, `HtmlView.get_default_computed_properties()`); each property opens to its declarations, winner first, overridden dimmed, shorthands as written, inherited values naming the ancestor. Reusable for 282: `style_model.*`, `computed_model.*`, `html_ui_styles_pane.*`, `html_ui_computed_pane.*`. Undo and redo through the real EditorUndoRedoManager are tested by `tests/devtools_harness/run.sh` (windowed editor and game under Xvfb, 42 checks); unit tests `test_html_ui_devtools_panes.h`.

## View transitions, text-transform and inline backgrounds, leftovers (task 270)

`ViewTransitions::start` only queues (`queued`, `queued_update`): Chrome 159 runs the update callback at the next frame, so `start_view_transition()` returns at once and a change made right after the call lands in the old state; a caller that needs the update done processes a frame first. `tick` runs `_run_orphans` (callbacks of transitions skipped or replaced before their frame, in order), then `_begin_queued` (old capture, callback, `_freeze` or `_begin_animation`), then `navigation_commit` for `reveal_due`. Types: `HtmlViewTransition.types` (+ add/remove/has/clear), `@view-transition { types: a b }`; `_sync_state` writes `Dom::set_view_transition(active, types)` (`STATE_VT_ACTIVE`, `STATE_VT_TYPES`, ElementState bits 30 and 31), read by `:active-view-transition` and `:active-view-transition-type()` (document element only). `before_load` dispatches `pageswap` with the old page's types (handlers run before the old capture); `navigation_commit` sets the new page's own types from `StyleEngine::get_view_transition_types()` and dispatches `pagereveal` (`HtmlEvent.view_transition`, null without opt-in); reload, hot reload and same-source loads fire neither. The UA sheet carries `-godot-vt-plus-lighter` as a second animation name on old/new, so an author animation replacing the fade drops the additive blend as in Chrome; `backdrop_item` draws the new page's canvas colour behind non-opaque images. Text: `TextTransform` is the case keyword in bits 0-1 plus `FULL_WIDTH` (4) and `FULL_SIZE_KANA` (8); `layout/text_transform_data.h` is generated from Chrome by `tools/gen_text_transform_data.mjs` (title-case digraphs, Greek iota subscript, Georgian untouched); `InlineBuilder::space_is_full_width` maps spaces left after collapsing to U+3000. Paint: `emit_background_layer` snaps the positioning area and a picture's phase to whole pixels as Blink does (every background image and gradient on a box starting between pixels); `emit_inline_decor` snaps the pieces' clips but builds the slice strip from the unsnapped fragments. Pixel fixtures `inline_bg_layers`, `vt_types`, `vt_slide`; `look_chrome.mjs` takes `CHROME_EXPERIMENTAL=1`.

The customisable select's arrow belongs to `:-godot-native-base` and the classic chevron to `:-godot-native-auto`, which also matches a classic select whose own border or background draws it (`appearance` 3, `author_styled_control()`), as Chrome keeps the chevron there (task 232 at its merge).

## Compositing leftovers (task 224)

A plain `opacity < 1` layer is a modulate; where `scan_opacity()` finds overlapping content it is a real group (`PaintOp::group_opacity`, a TRANSPARENT canvas group with `fit_empty`, faded by `_set_group_opacity`), or a viewport layer when the subtree needs groups of its own (rounded clip, filter, mask, shader, blend, backdrop, nested group opacity); subtrees over 400 boxes count as overlapping. `ViewportSpec` can carry a filter (`filter`) or a chain of steps (`stages`: a run of CSS functions is one filter step, a shader one material step, each a canvas group over the previous step's picture); the filter's canvas group holds only the viewport's picture, which is how "canvas groups do not nest" is worked around (filter around rounded clips, masks, other filters, backdrop-filter). A viewport is Chrome's backdrop root for `backdrop-filter`. Viewports with normal blending draw as a premultiplied picture, with no back buffer copy and no blend shader. `FilterSpec`: `MAX_SHADOWS` 4, `ops[]`/`op_count` keep colour functions between shadows in place; each shadow is cast by everything before it; a list with two or more blurred shadows is a stage chain split at each blurred shadow after the first (`build_filter_chain()`, `filter_is_mixed()`), each step reading the exact picture before it in its own viewport, as Chrome. `background-blend-mode` (not reset by the `background` shorthand): the background becomes an isolated viewport, each blended layer a nested blend viewport. Absolute boxes are clipped by an overflow ancestor only if their containing-block chain reaches it (`containing_chain_reaches()`). Rounded clips inside a canvas group are still rectangles. HtmlView sets `RenderingServer.viewport_set_keep_back_buffer_alpha` on its viewports (off by default elsewhere; RD `RenderTarget::keep_back_buffer_alpha` makes `render_target_copy_to_back_buffer()` pass `alpha_to_one = false`; GLES3's copy already keeps alpha), so blends and backdrop filters inside them see real alpha and the blend shader's black-means-nothing guess is gone (`blend_alpha_context` 0.000% off). A faint 1 px rim remains at rounded corners of a background-blend-mode box: the edge coverage is applied to the blended layer and its backdrop both, where Chrome clips the blended result once. Fixtures: opacity_group, drop_shadow_many, filter_nested_clip, backdrop_in_group, background_blend_mode, filter_chain (Chrome twin), overflow_body_*, blend_alpha_context, gradient_radial_transparent (passes with 311). Cost on 60 slots: overlapping groups +1.2 ms, viewports +2.4 ms, a container fade or non-overlapping leaves +0.

A rounded background that blends (`background-blend-mode`) is drawn as rectangles and clipped once through the border radius, as Chrome does, when every layer clips to the border box (`display_list_builder.cpp`), so its rim holds no unblended colour.

## Border patterns, layout units and collapsed edges (task 256)

Replaces the "Not done" tail of "Pixel-snapped boxes and collapsed borders (task 247)". Collapsed borders: `resolve_collapsed_borders` records the winner of each grid-line segment and builds `LayoutTree::collapsed_grids[table]` (`CollapsedGrid`, a `CollapsedEdge` list in Blink's paint order, joint shifts from a port of `ComputeEdgeJoints`/`CompareForPaint`: the joint winner runs through, the loser stops half its width short); `layout_table` fills the grid-line positions after layout; the display list builder emits one `PAINT_BOX` per edge, snapped to pixels, as a one-sided border (top for horizontal edges, left for vertical), so a rowspan cell paints only the segments it wins, a dashed line is fitted per column or row, and a cell's border-radius never rounds the lines (`Box::collapsed_paint` is gone). Border shader: `dash_side()` and `path_dash()` in `canvas_painter.cpp` port Blink's `styled_stroke_data.cc` and `box_border_painter.cc` (dash 3w/gap 2w up to 2 px, 2w/w from 3 px, gap fitted to end on dashes, square dots up to 3 px with whole dots at the ends, a rounded box as one closed path from after the top-left corner with the centre line inset by whole pixels, quarter-corner lengths by Ramanujan). Layout units: specified widths and heights (`block_layout.cpp`, `positioned_layout.cpp`) and table columns are truncated to 1/64 px (`floor_lu`, the last column takes the remainder); `layout_unit_floor()` in `paint/display_list.h` does the same for positions at paint time. Fixtures `border_dash_*`, `border_collapse_dash`, `border_collapse_radius` (regenerate with `tests/pixel/make_dash_fixtures.py`), parity `table_percent_layout_units`. Remaining: elliptical-corner dash thickness at the apex.

## Computed values, stretched cells and grid track rounding (task 269)

`ComputedStyle::background_layers_unpainted` holds the background layers of an element with no image; only the serialiser reads it (`bg_layers_of()`), so painting and the "has a background" checks still see an empty `background_layers`. `BackgroundLayer::position` defaults to `0%`; the shorthand serialises one `x y` pair per layer. `outline-width` and `column-rule-width` keep their snapped width under style `none` (borders still compute to 0). Tables: a cell remembers whether a box under it has a percentage height or min/max-height (`TCell::pct_below`, stopping at nested cells); when its row stretches it past its natural height it is laid out again with `forced_height` at the row's height, so the percentage resolves against the stretched cell (unstretched cells keep the first layout, as Chrome's quirks results need; vertical-align still uses the first layout's `content_h`). Grid: a track list rejects a line-name group directly after another (not in subgrid); percentage tracks floor to 1/64 px in `build_tracks`; in a definite axis flex tracks are shared out by `expand_flex_as_blink()` (sets of adjacent identical fr tracks ending at floor(float32 fr size × cumulative factor), the last set to the end of the space), falling back to the old code for content-held flex tracks, fr sums below 1 and indefinite axes; `snap()` is unchanged.

## Tooltip tails at corners and in vertical writing modes (task 241)

Added to "Anchored containers and tooltip tails (task 235)". `AnchorSession::side_of()` returns the `AnchorSide` and an `AnchorCorner`: for a box beside its anchor on both axes the side is the nearer edge (the vertical one on a tie, as Floating UI, Radix and Tippy keep an arrow on an edge) and the corner names the pair, read by `anchored(-godot-corner: ...)`. `LayoutTree::AnchorPlacement` carries side, corner and writing (`AnchorWriting` bits `ANCHOR_WRITING_VERTICAL`, `_BLOCK_START_HI`, `_INLINE_START_HI`, packed from `WritingDir` by `AnchorSession::pack_writing()`) through `AnchoredState` to `ContainerInfo` and `ContainerQueryInput`; `set_anchored_state()` restyles when any changes. `eval_anchored()` maps the logical `-godot-side` values (`block-start`, `block-end`, `inline-start`, `inline-end`) from side and writing. `LayoutEngine::layout_cross()` clears `rel_done` before it lays a box out, so a vertical anchored box that a `position-try` fallback lays out again lays its positioned children out again (`layout_positioned()` skips a box whose `rel_done` is set). The built-in `::-godot-tooltip` reads the same side through `data-side`. The zero-width-side hairline on rotated boxes was fixed by task 247's `max(cov_o - cov_i, 0)` border ring; pixel fixture `border_zero_side_rotated` guards it. Pixel fixtures `tooltip_tail_corner_*`, `tooltip_tail_vertical_*` compare against Chrome twins (`make_tooltip_fixtures.py`), parity `pos_anchor_try_vertical_child`.

## Skipping content: content-visibility, contain-intrinsic-size and fragments (task 324)

`content-visibility: hidden`, and `auto` while the element is not relevant, skip the layout of their contents. `FlowCtx`'s `ContentSkipScope` (`layout/layout_internal.h`) empties the box's child list while `layout_block`, flex and grid run, so the box gets the size containment result. `Box::contents_skipped` tells paint (`collect` and the contents are not walked), hit testing, `compute_overflow`, `shift_subtree`, positioned layout (`in_skipped_contents`) and the dump. `LayoutEngine::cv_is_skipped`, `size_axes` and `contain_intrinsic` are the shared answers: `size_axes` includes container-type and, for an auto box, both axes while skipped. `contain-intrinsic-*` is `ComputedStyle::contain_intrinsic[2]` (physical axes; the logical properties map through writing mode), and its `auto` remembers `LayoutTree::cv_remembered`, recorded after every layout (`collect_content_visibility`) for boxes that are not skipped. An auto box is skipped unless its node is in `LayoutTree::cv_relevant`, which `HtmlView::_content_visibility_pass` maintains after layout and on scroll, resize or focus change (`view/html_view_content_visibility.cpp`): three full judgements, then add-only, each followed by an incremental layout of the nodes it marked dirty. The margin is 1.5 viewports per axis, measured in Chrome 159. Geometry queries call `_force_geometry`, which lays the skipped subtree out in place (`LayoutEngine::layout_skipped_contents`, `Box::contents_forced`), as Chrome does for `getBoundingClientRect`; the box's own size is kept. `HtmlView::scroll_to_fragment()` is fragment navigation (the `:target`, `_reveal_ancestors` which opens closed `<details>` and removes `hidden=until-found`, scroll). On 1500 auto sections: load 1730 to 342 ms, a scroll step 60 to 10.6 ms, a text change 76 to 5.8 ms. Since task 343 (below) `contain`, tables and find in page are done.

## Quick clicks on file inputs (task 305)

A press and release inside one frame (a quick click, or a Playwright click) opens a file input's chooser like a held one: the activation runs inside the press, and on the web `input.click()` is called in the same DOM `mousedown` handler, with the user activation alive. Test drivers must put Playwright's `filechooser` interception in place before the click (register the listener, then round-trip to the page): a click that beats it opens a chooser nothing reports, on any page (TASKS.md trap 144). `tests/file_dialog_fallback/check.gd` checks same-frame clicks natively.

## Completion asks the engine (task 314)

`LangMedia` (`language/lang_media.*`) lists media features by trying each candidate against `css_media_query_matches`, which evaluates only features it knows, and learns keyword values by trying a pool across environments that each change one setting. `LangModel` (`language/lang_model.*`) types a path (`a.b[0].c()`) from `LangScriptInfo` (declared or inferred types, dictionary-literal keys, `class_name` and inner classes with their `extends` chain, read by a line scan and never run), the Variant tables, ClassDB and the row variables of enclosing `bind:for` rows. Unknown types offer nothing. The scripts consulted are those `ProjectIndexSnapshot::get_member_candidates()` returns for the page, so a narrower answer there (the screen's scripts from its `.tscn`, task 299) narrows the types with it. `LangCompletionKind` gains `COMPLETION_MEDIA_FEATURE` and `COMPLETION_METHOD`. `src`/`href` lists rank the files the element is for first (`file_kind_for`). The built-in tag and attribute lists are checked by tests against the HTML parser, the user agent style sheet and the image loaders; a UA-styled element that is deliberately not offered (obsolete HTML) is named in that test. While a live-template or Emmet field is being typed the list does not open by itself. The hover rows for `video`, `iframe` and inline `svg` say supported, `canvas` partly (it shows a texture, SubViewport or Image a script hands it; no `getContext()`).

## The tester settles screens (task 354)

`HtmlUITester::step()` and `settle()` also advance the enter state of a screen that sits in an `HtmlScreenStack` (`HtmlScreenStack::step_states_for_test()`, which runs `_tick_entering()`: two frames, then `-godot-screen-active`), so a screen opened by a click is settled and no longer shifted or transparent by its enter style when the test acts on it. Since hit testing follows transforms (3D transforms), a test that clicked a still-entering screen hit what lay 48 px to the left of its target.

## Anchors: two writing modes and oversized boxes (task 333)

Try tactics (flip-block, flip-inline, flip-start) read two writing modes, as Chrome 159 does. The box's own mode decides which insets and margins trade places. The containing block's mode decides which `anchor()` and `anchor-size()` keywords are mirrored (only when the property itself is flipped), how a position-area and the alignment flip, and flip-start's side map. A `self-*` area flips in the box's own mode. A flip-start with another flip is reduced to Blink's canonical order (block, inline, start: `start block` is `inline start`) and its insets, margins, sizes and `anchor()` sides are rewritten in one go (`flip_style_combined()`, `try_tactic_transform.h`: the inverse transform names which property a side reverts from, in the box's mode, and the transform moves the keywords in the containing block's); `pos_anchor_try_start_combo` holds 16 mode pairs (task 394). `AnchorSession::place()` aligns a box that is too big for its position-area cell like Chrome: the default alignment is unsafe against the cell, then the margin box is kept inside the containing block's padding box, its start winning when it is bigger; a scroll container, or the viewport, instead lets it overflow on the side it scrolls to (`cb_scrolls`). `unsafe` is where the alignment says. `safe` starts at the cell's start. A box with exactly one auto inset (`normal` only, inside a position-area) sits at the other inset, unclamped. `anchor-center` always aligns. The same rules apply to `justify-self` with both insets set and no area. The `self-block-*` and `self-inline-*` position-area keywords are parsed.

## Background lists and 1/64 px sizes (task 339)

`ComputedStyle::background_written` (`BackgroundWritten`) keeps, per background longhand, the number of values written and the values, for the serialiser only: `background_layers` stays one entry per image with every list cycled over it for painting, while `bg_written_text()` prints the list as written (no write: the initial value alone; `background-image` counts its entries so `none, none` survives the layers being dropped). The parse, the inherit/initial copy (`BackgroundWritten::copy`) and the background-position interpolation fill it. The `background-position` shorthand prints max(x count, y count) pairs, the shorter list cycling. Flex/grid sizes: `FlexGrid::snap_floor()` truncates a specified length to 1/64 px in `length_to_border_box`, as Chrome's LayoutUnit. `GridLayout::contribution(kind 2)` returns the min-content contribution when the preferred size is a definite length (CSS Grid 6.6 minimum contribution), so such an item holds an `fr` track open.

## Vertical and ruby leftovers: incremental layout with flows, overhang, underline position (task 253)

`layout_cross()` keeps `Box::cross_rect`, `cross_size`, `cross_pf`, `cross_cf` and `cross_valid`, which `shift_subtree` and `map_frame_subtree` keep in step; when `cache_enabled` it undoes its previous map before laying the box out again, invalidates the box's own cache entries, and settles summaries before mapping. `LayoutEngine::layout_cross` ignores a stale position when `p_origin_frame` is set, and resolves a box's percentage padding and margin against the parent's inline size through a private style copy. `FlowCtx::finish_page()` ends a page's layout. Incremental layout still falls back to full when a positioned box's containing block is not the initial containing block in a document with flows, a relative box sits inside a box of another flow, a positioned box was added or removed, or the page's own flow changed. On 200 paragraphs a text edit costs 0.15 ms (was 4.6) on a vertical page, 2.6 ms (was 24.7) with ruby. Contract additions: `ComputedStyle::ruby_overhang`, `text_underline_offset`, `text_underline_position` (TEXT_UNDERLINE_* bits), `display_was_inline` (a block-level abspos box in inline content gets a block's static position); `Box::ruby_base_w`, `ruby_ann_w`, `ruby_ann_size`; `Piece::oh_start`/`oh_end` (ruby overhang, at most half the annotation's font size, never at line ends or beside another ruby column or atomic inline). `RUBY_POSITION_ALTERNATE` and `RUBY_POSITION_INTER_CHARACTER` are removed (Chrome 159 rejects them). `vertical-align` shifts in vertical-lr are computed in over/under terms and negated, top and bottom swapped. A used font's extent counts for `line-height: normal` in vertical lines too (centred on the central baseline). A string emphasis mark is its first character in the text's font at half size. Not done: form controls rotating in vertical text, complex ruby (several rb and rt), text-decoration-skip-ink.

## Rounded edges as Chrome draws them (task 340)

Rounded edges are matched to Chrome 159 (Skia). A coverage is made from `shape_sd`, which moves a curved edge 0.05 px inside the arc (`ARC_INSET`), because Skia flattens curves to chords that lie inside it; `shape_sd_exact` is the true distance, for dashes and shadows. A box's background and border are one picture covered once by the outer edge (`draw_box`), not two covered separately. When a rounded box has a background colour and a gradient or url() image as its bottom layer, clipping to the border box, the colour is carried under that layer (`PaintOp.color` on a PAINT_GRADIENT, a rect inside the image's clip group) so the edge covers both once; upper layers still compound, as in Chrome. Radii are resolved and scaled against the pixel-snapped box, as Blink does (a `clip_geometry` overload). A radius longer than half a side (a lone large corner, `border-radius: 100% 0 0 0`) is drawn by `shape_sd_general`. Judge changes to any of this with `tests/pixel/edge_stats.py` (signed edge statistics) and the `rounded_*` fixtures (`make_rounded_fixtures.py`).

## Layout pane, box model editing and the Styles pane's DevTools extras (task 282)

`editor/layout_model.*` (pure, no scene types) is the Layout pane's half that can be tested without a window: `LayoutModel::parse_tracks()` reads
the used track list `HtmlView.get_computed_style("grid-template-columns" / "-rows")` answers for a laid out grid (`[full-start] 120px [main-start] 312px`),
`parse_areas()` reads `grid-template-areas`, and `grid_geometry(content, columns, rows, areas, column_gap, row_gap, justify, align)` turns them into the
tracks, the lines (numbered from both ends, with the template's names and the `name-start` / `name-end` the areas imply), the gutters and the area rects; a
justify-content / align-content of centre or end moves the tracks off the content edge, space-* and RTL grids are not modelled. `flex_geometry()` takes the
items' border boxes and margins as the page reports them and returns the lines (items grouped by cross position), the hatched space between items and
lines (gaps and justify-content's free space) and the separators between lines. `box_edit(property, text, context)` turns a box model field's text into
declarations: a number is px, `-` removes the declaration, a border-box element's width and height take the padding and border in, a border width on an
element with no border style also writes `solid`, a negative padding or an unknown word is an error that writes nothing.
`editor/html_ui_layout_pane.*`: `HtmlUILayoutOverlay` (a Control over the preview, under the selection overlay) draws what the pane switched on, in the
stage's coordinates (`px = 1 / zoom` keeps lines one screen pixel wide); `HtmlUILayoutPane` is the "Layout" tab: the box model, the overlay settings (line
labels none / numbers / names, track sizes, area names, extend lines; kept in the project's editor metadata `html_ui/layout_overlay_settings`) and a checkbox,
colour and Select button per grid and flex container of the page. A container is identified by its `data-hu-n` node index, like the selection; the
list is built only while the tab is shown (`HtmlUIEditor::_refresh_layout()`, `editor/html_ui_layout_edit.cpp`), the geometry of the switched-on ones is
read after every reload and selection change. `HtmlUIBoxModel` is editable (`set_editable(true)`): a click opens a line edit over the number, Enter writes,
Esc cancels, `field_edited(property, text)` goes to `HtmlUIEditor::_box_edit()`, which writes through `HtmlUIEditorTools::write_properties()` (so the
toolbar's "Write to style attribute / matched rule" applies); the Styles tab's diagram and the Layout tab's are both editable, the debugger tab's is not.
`editor/style_tools.*` (pure): `step_value()` (Up/Down in a value field: 1, Shift 10, Alt 0.1, Ctrl 100, the number nearest the caret, unit kept),
`declaration_tooltip()` (selector and specificity, and for a struck declaration what beat it; the matched rule dictionaries now carry `specificity`),
`rule_text()` / `own_declarations_text()` (Copy), `diff_lines()` (Changes). `editor/html_ui_changes_pane.*` is the Changes tab: a line diff of every file the
session touched against its text when first opened or edited (`HtmlUIEditor::change_originals`), and "Revert all". The Styles pane shows "N elements" on a
rule that applies to more than one (`used_by`, from `query_selector_all()` with `PreviewMap::matching_query()`). Tests `[HtmlUI][EditorTools][LayoutPane]`
and `[StyleTools]`; the windowed one is `modules/html_ui/tests/layout_harness/run.sh`.

## Nested groups, SVG references, mask-border and text stroke joins (task 240)

Canvas groups do not nest, so `paint_atomic()` puts a viewport between two of them. `wrap`: an element that needs a group (mask, clip-path as a group, filter, material) while `real_depth > 0` is drawn into a normal-blend viewport (`ViewportSpec`), which resets `real_depth`, and the viewport's picture is a plain item in the outer group. `outer_mask` / `outer_material`: a mask beside a filter, material or shader chain, or around content that needs groups of its own (`scan_opacity(..).nesting`), is pushed as `[mask group][viewport]` first and the rest of the element is painted inside it with `real_depth` 0 again (the element's opacity and 2D transform go to the outer layer, `taken`). A faded `-webkit-box-reflect` inside a group is drawn in a viewport. `scan_opacity` counts an element's own `clip-path` only when asked to (`p_own_clip_nests`).

Masks: `MaskSpec::MAX_LAYERS` 8 plus a folded clip layer, `MAX_TEXTURES` 4. A mask-box-image (`mask_border_*`, `BoxReflect::mask_geometry`, `BorderImageGeometry`) becomes a `MaskLayerSpec` through `box_image_mask_layer()`: a gradient with the default geometry is the gradient layer, an image with the default geometry is the image layer, anything else is composed on the CPU from `border_image_pieces()` (shared with border-image) into a cached `ImageTexture` (`mask_border_cache()`). `MaskLayerSpec::period` carries the `mask-repeat: space` gap (slot 3 of an image row). An SVG `url(#id)` is `svg_serialize_reference()` (the element written into a small SVG), rasterised with ThorVG, as an IMAGE layer; a `clip-path: url(#id)` is such a layer with composite 2 (intersect) at the top of the stack. ThorVG renders every `<mask>` as luminance, so a `mask-type: alpha` mask is written as a `<g>` instead and its alpha is the mask. `css_resolve_url` leaves `#frag` alone.

Text stroke: the text server's ring is kept (round joins, whole-pixel width); `draw_miter_corners()` adds, at each outline corner turning more than about 30 degrees, the wedge from the round join to the miter tip (limit 4), in the stroke's colour, for opaque strokes. The ellipsis glyphs are stroked in `_draw_text`. Fixtures: `nested_mask_in_clip`, `nested_clip_in_group`, `mask_with_filter`, `mask_many_layers`, `mask_repeat_space`, `mask_svg_ref`, `mask_border`, `box_reflect_slices`, `text_stroke_ellipsis`, `text_stroke_miter`. Not done: `url(file.svg#id)`, more than 4 image layers in a mask, `space` on gradient mask layers, sliced gradient sources, miter joins on translucent strokes.

## Scrollable overflow, RTL origin and short scrollbars (task 287)

Scrollable overflow follows Chrome (`compute_overflow`): `transformed_overflow()` maps a child's overflow by `transform_box_matrix()` (parent perspective included; a corner behind the viewer leaves the child as laid out). A box or page that scrolls from its right or bottom edge (`scroll_min` set, RTL or vertical-rl) takes no overflow past that edge (`from_right`/`from_bottom`), and an RTL container's inflow margin uses the specified left margin when the over-constrained one is negative. `ScrollbarArrow::tip` and the `scrollbar_arrow_shape()` table in `html_view_scroll.cpp` hold Chrome 159's arrows by bar length; `ViewScrollbars::palette().hover` is Chrome's contrast blend (`GetContrastingColorForScrollbarPart`: ratio 1.8 against itself, then 3:1 against the track, darkest #202124). `bar_touch_press` gives a touch on the track or buttons to the page when the scroller's own `touch-action` is none; the thumb always drags. `tests/scroll_probe` is the Chrome-against-HtmlView check for scroll sizes and positions (`run.sh`; `node probe.mjs` refreshes the Chrome numbers). The frame after a wheel notch on 5,000 rows is the display list and canvas item rebuild (layout and style about zero), left to task 203.

## Multicol clone (task 297)

`McCandidate::res_top` and `res_bottom` are the edges the cloned blocks a cut passes through repeat. `mc_fill` shortens each column by the bottom edges and gives the next column the top edges (`McFill::tops` and `bots`). `MulticolState::delta()` adds the column's top edges to everything in it, and `clone_ancestor_edges()` places each piece of a cut block under or above its cloned ancestors' edges. `Ifc::hyph_kern` is the pair kerning that Chrome drops at a dictionary break: it is added to the line width and the piece but not to min-content, which keeps the word's shaping. In `emit_inline_decor`, `has_left` and `has_right` map first and last to the physical sides for RTL. `gen_currency_data.mjs` now emits `name_symbols` and `plain_accounting` masks, `indian_accounting`, and `cur_name_extra` (the two and zero plural names of he and ar); `view/html_locale_currency_data.h` is generated, regenerate it rather than merging by hand. A web export needs `internationalization/locale/include_text_server_data` for ICU line breaking. Hidden pieces of an ellipsized inline are the open item: Chrome keeps them at natural positions.

## Stylesheet colours read the language index (tasks 289, 299)

`EditorStylesheetColors` owns no scan: it groups the variables of `EditorHtmlLanguage`'s `ProjectIndexSnapshot::get_variable_index()` and says `changed` only when the groups differ; `set_language()` gives a test a service of its own. The code editor hands its analysed unsaved text to `EditorHtmlLanguage::update_buffer_document(doc, unsaved)`, debounced by `set_buffer_delay` (0.2 s); open buffers are put back after every scan and `forget_buffer()` runs when the editor closes. `@property --x { initial-value }` is a `StylesheetVariable` with `initial_value` (selector `@property --x`), used by `_lookup` only when nothing else declares the name; the Theme ignores it. `StylesheetVariableIndex::resolve()` builds a name map, so lookup no longer reads every variable (a 9,000-variable project went from about 765 ms to about 28 ms per resolve). `lang_find_value_colors` finds the colours inside a value (shorthands, shadows, gradient stops) for the Styles pane's swatch, and `write_color_in_value` writes a pick through `lang_format_color` in the old notation. `ProjectIndexSnapshot::get_screen_scripts(html)` comes from the `.tscn` nodes whose `document = ExtResource` is that page (`lang_scan_scene_screens`): the HtmlView's script, then the scene root's; handler and member candidates list them after the component's script and before every other script. Lazily built tables that the language service's workers reach (`css_property_from_name`, `css_initial_style`, `css_property_apply_order`, `implicit_shader_syntax`, `first_part_allows`) are function-local statics; `pseudo_lists`, `at_rule_items`, Emmet's `property_list` and `lang_builtin_templates` are built under a mutex.

## Typewriter leftovers (task 304)

Accept: `HtmlView::_on_action()` hands the accept action (`_is_typewriter_accept()`: `ui_html_typewriter_accept` if defined, else `ui_accept`) to `TextFx::advance_all()` after the page's `action` event and the virtual cursor, when `typewriter_accept` is on and `TextFx::has_running()`. Nesting: while walking a typewriter root's text, `Walk` records each descendant that has a typewriter style as a `Delegate` run (outermost only). The outer schedule gives the run no time; `_advance()` stops at the run's start, lets the nested root go (`held` false) and copies its reveal times into `revealed_at` for `age()`; it goes on at the run's end when the nested root has finished. `TextFxRoot::runs` makes the outer reveal not hide the run (the nested root's own link does). `_finish()` and `_restart()` cascade to nested roots; `advance()` and `continue_reveal()` go to the active nested root; `advance_all()` starts only at roots with no parent. Waits inside a run belong to the nested root. Generated content: `_build()` indexes the `::before` and `::after` container boxes by element, and `Walk` adds their text boxes (`_element_of_grapheme()` uses the pseudo box's owner). Shadows: `Shadow::current_color` decides `GlyphFxDraw::alpha_only` per shadow. Vertical glyphs with a rotation or scale draw under a page-axes transform about the cell centre (`fx_t`, composed with `turned` for sideways glyphs). Script effects cost about 0.25 µs per glyph native and in wasm (500 glyphs about 0.12 ms a frame), so there is no batched call.

## HTML/CSS editing leftovers (task 307)

Adds to `language/lang_editing.*`: `MATCH_QUOTE` in `lang_find_match` (string tokens and attribute values), `lang_shift_fold_ranges(ranges, line_map, blank_lines)` (the document's folds in the text's lines while the document is behind), `lang_replace_in_tag_name` (a typed range inside a tag name yields edits for both names), and an escaped-close and partial-comment model in `lang_toggle_comment` (`*\/` for CSS, `--&gt;` for HTML). `language/lang_script_tokens.*` tokenizes `<script>` text for colour (`lang_script_dialect_for_type`: JavaScript, JSON or plain; `TOKEN_SCRIPT_COMMENT/_KEYWORD/_STRING/_NUMBER/_PUNCT`). `HtmlCodeEditor` sets the metas `toggle_comment` and `jump_to_match` (Callables) beside `reformat_code`; `TextEditor` uses them for its Edit and context menus (`_make_context_menu`). `add_context_menu_entries()` extends the TextEdit menu of the Source view. The folding shortcuts are `script_text_editor/toggle_fold_line`, `fold_all_lines` and `unfold_all_lines`. `_rename_tag_pair` runs from `_handle_key` for typed name characters, `ui_text_backspace` and `ui_text_delete`, after a cheap text test. `LangDialect::build` lists `--theme-<Type>-<item>` names from ThemeDB for colours, constants and font sizes (a `[SceneTree]` test, since the default theme exists only then). `LangWebTypesOptions::folder` is the res:// folder the file is written to, and a component's `source.file` is relative to it. Tests: `[Editing]`, `[WebTypes]`, `[LanguageServer]`, `tests/html_editing_leftovers/run.sh`.

## Theme sheet leftovers (task 301)

`make_stylebox` picks the StyleBox. Order: `-godot-stylebox`, then `border-image` (`make_border_image_box`, StyleBoxTexture), then a top background image or gradient on a box with no border, radius or shadow (`make_gradient_texture` gives a 128x128 `GradientTexture2D`; linear is exact for sides and corners, radial is a unit-square ellipse), then StyleBoxFlat or StyleBoxEmpty. A gradient on a shaped box falls back to its middle colour, an image is skipped, and both warn. `corner_radius_px` maps 50% or more to 9999, which StyleBoxFlat clamps to a pill. `apply_text_extras` runs after the item loop (the plain text colour would otherwise overwrite the selection colour) and sets `outline_size`, `font_outline_color`, `caret_color`, `selection_color` and `font_selected_color`; `[item]` still wins. `StyleEngine::get_matched_declarations(dom, node, pseudo)` reads the rules of a pseudo-element, used for `::selection`. `RuleInfo::selection` and `names_state` mark such rules for warnings. Separately, `SceneTree::process_timers` skips re-entry from a nested main-loop iteration (the editor progress dialog), which had erased a timer twice (`list.h:228`).

## Input glyph leftovers (task 300)

The device-switch window (`HtmlInputDevice::note_event`, 300 ms of mouse motion) runs on the wall clock (`OS::get_ticks_msec()`), not game time: it measures the player's hand, so `Engine.time_scale` and a paused tree do not stretch it; the pause menu, where prompts matter most, runs with game time stopped. Key names follow the keyboard layout (`key_name()`), not the engine's compile-time names: on an Apple layout Meta is "Command" and Alt is "Option" (glyphs `keyboard_command` and `keyboard_option`), and a Command-or-Control autoremapped binding is Command there and Ctrl elsewhere whatever flags the recording machine stored. `HtmlInputGlyphs::set_platform_override()` forces a layout for tests. `html_ui_input_glyphs=no` leaves the glyph table out (no `HTML_UI_INPUT_GLYPHS`); `builtin_svg()` then returns "" and every prompt is text (task 300).

## Select and switch leftovers (task 309)

Parity references: a `<select>` keeps the layout it had before a web font arrived (Blink does not lay it out again), which puts its text 0.5px high in a reference taken with the font loading late. `chrome_dump.mjs` and `chrome_shot.mjs` lay every select out again once the fonts have loaded, so a reference is the settled layout; the engine's select baseline is that one and needs no extra rounding. `css_selector_matches` applies the internal-part guard ('a part answers only to selectors that name it') to the outermost selector and to `:has()` candidates only, never to the argument of `:not()` or `:is()` on the part itself. A customizable select's picker part carries `STATE_POPOVER_OPEN` (not `STATE_OPEN`, which is the select's); invalidating it dirties the select's options, which inherit from it. `:-godot-themed` rules do not apply to `appearance: base-select`. A switch's top margin is `max(0px, 16px - 1.2em)`, so its label shares a checkbox's baseline.

## Video audio keeps its pitch (task 325)

A `<video>` is a `VideoStreamPlayer` whose `preserve_pitch` follows `preservesPitch` (default true, set on creation in `MediaHost::_sync_video`, changed by `HtmlElement::set_preserves_pitch`): at a `playbackRate` other than 1 within 0.25 to 4 the audio is time-stretched (`AudioTimeStretch`, WSOLA) so it keeps its pitch; outside that range or with it false the pitch follows the speed (task 325).

## List marker shapes, marker role, color-mix text, built-in emoji face (task 332)

`Box::marker_shape` (1 disc, 2 circle, 3 square), `marker_ascent`, `marker_start_shift` and `marker_symbol` mark the text box of a symbol marker. `emit_marker_shape()` in `paint/display_list_builder.cpp` draws the shape from the fragment (horizontal: `x = rect.x + shift + 1`, `y = baseline - asc + 3*(asc-asc*2/3)/2`; vertical: `x = rect.end.x - across - size`, `y = rect.y + shift + 1`; rtl from the right end). The box holds a zero width space, so widths do not depend on the glyph: outside the box is `asc*2/3+8` wide (the height in vertical flows), inside the end margin is `symbol_w - 1 + font_size` on the physical end side. `ROLE_LIST_MARKER` (70) is bound in `AccessibilityServer` only and mapped to `ACCESSKIT_ROLE_LIST_MARKER`. `css_serialize_color_mix()` (`style/style_serialize.cpp`) writes registered computed values and `get_style()`. `html_ui_emoji_font` (`config.py`, `SCsub`, `layout/emoji_font_gen.py`) generates `layout/emoji_font_data.gen.h` and defines `HTML_UI_EMOJI_FONT_ENABLED`. Known: a resolved mix serialises as rgb(), not `color(srgb ...)`.

## Containment, content-visibility on tables and find in page (task 343)

`ComputedStyle::contain` holds the bits (`ContainBits`). `contain_box_applies()` and `contain_size_applies()` say where it applies: not a non-atomic inline, ruby, or an internal table box except cell and caption; size also not a table or cell. `used_contain()` adds layout, style and paint for `content-visibility` auto and hidden, including on a table. `contains_layout()`, `contains_paint()` and `clips_contents()` are the answers layout and paint read. `size_contained_axes()` ORs in `contain: size` and `inline-size`. `used_content_visibility()` is `content-visibility` as it takes effect: visible on a table and on every table part except a cell and a caption, and `can_skip_contents()` follows the same rule. Layout and paint containment add to `makes_containing_block()`, `establishes_bfc` and `is_stacking_context`; `clips_contents()` drives `clips()`, `compute_overflow` and hit testing (paint containment clips like `overflow: clip` but computed `overflow` stays `visible`). A layout-contained box has NaN baselines (set before `cache_store` in `layout_block` and `layout_box`, so an inline-block sits on its bottom margin edge), and `layout_block` records its inputs, so a size-contained auto-size block with a formatting context is an incremental region root (`size_axes` in the `isolated` test). A size-contained flex or grid container has a definite block size, so its items stretch to it. Find: `view/html_view_find.cpp` builds streams per inline formatting context from DOM text (a block, `<br>` or inline-block ends a run); a laid-out node contributes its box's processed text, an unlaid one its collapsed text. Rectangles come from `html_ui_text_range_rects()` (`layout/text_range_rects.*`, the shaped text's selection). `FindHighlights` reaches the builder through `DisplayListContext::find`, keyed by `BoxId`, rebuilt after each layout; `emit_text` paints a box behind a match (Chrome's #ffff00, current #ff9632). A current match under a closed `<details>`, `hidden=until-found` or skipped `content-visibility: auto` is revealed through `_reveal_ancestors` (`beforematch`).

## Paint leftovers (tasks 327, 306, 345, 338)

A rounded overflow clip is a CLIP_ONLY canvas group, and a backdrop pass cannot read through one. When `subtree_has_backdrop()` finds a backdrop-filter below it, the padding-box content is pushed as a normal-blend viewport layer inside the clip group, which cuts that picture to the rounded shape. This is a backdrop root, so the page behind a translucent box is not in it.

`svg_external_reference()` writes another file's `<mask>` or `<clipPath>` under a root of our own. The file's content goes into `<defs>`, user space is the element's box in px, and an alpha mask becomes the group it holds.

`MaskSpec` image layers beyond `MAX_TEXTURES` are packed by `pack_mask_images()` into one ImageTexture (shelf, 1 px extruded edge, cached in `mask_border_cache`, at most 4096 square). The painter gives layers with the same texture one sampler slot.

`html_ui_rasterise_gradient()` (`canvas_painter.cpp`, sharing `gradient_geometry()` and `resolve_stops()` with the shader rows) rasterises a gradient for the sliced mask-border path. Gradient op rows carry the `mask-repeat: space` period in slot 11.

Elliptical dashed corners: `path_dash` uses `ell_foot` (Newton, nearest point on the centre-line ellipse) and `ell_share` (Gauss-Legendre arc length).

The 3D pointer: `proj_active`, `proj_matrix`, `proj_outer` and `proj_base` in the builder's layer state carry the projection that `pointer_for()` unprojects through (`Matrix4::unproject_to_plane`). An element's own projection is passed as `p_projection`. Nested projections are not handled. `bg_node` names the element whose own painting is being emitted, for script shader parameters on its backgrounds. A shader background that reads the pointer gets a material spec per tile (2 to 256 tiles). Tests: `test_html_ui_paint_leftovers.h`.

## Theme variants per subtree, stylesheet link components (tasks 329, 323)

Append to "Theme variants and root font scale (task 266)": `Theme::stylesheet_variant` (a saved property) replaces `ThemeDB`'s effective variant in that Theme's `_apply_stylesheet` (a name that says no colour scheme is light). With no sheet it still emits `changed`, so the pages under it restyle. `HtmlView::_get_effective_theme_variant` is the view's own `theme_variant`, else the nearest Theme up the Control/Window chain with a variant, else ThemeDB's; `_sync_theme_variant_attribute` and `_apply_accessibility_environment` use it, and `NOTIFICATION_THEME_CHANGED` restyles when it moved. `ThemeDB::page_variants_collector` (set by `register_types`) lets `get_theme_variants()` add `HtmlView::collect_page_theme_variants` (`ThemeStylesheet::collect_variants` over each live view's sheets). Follow-OS also polls: `ThemeDB::_arm_os_poll` arms a one-shot `SceneTree` timer of `os_poll_interval` (1 s, scaled time, process-always), re-armed from `_poll_os_color_scheme` and on a new SceneTree. The web `DisplayServer` reports `matchMedia('(prefers-color-scheme: dark)')`.

Append to "Stylesheet links (task 264)": `expand_imports` wraps what an `@import` brings in the rules its conditions name (`import_wrapper`: `@layer name {`, `@supports (…) {`, `@media … {`), opening on the piece's first line and closing on its own line after it, so `Segment` line mapping is unchanged and nested imports compose. A vector component is a `PathTarget` whose info takes the parent's hint (`INT` for the `i` vectors); `StylesheetLinkEditor::_decorate_components` adds one `StylesheetLinkButton` per component, and `set_link_with_undo` sets the value through the whole vector. `StylesheetLinks::get_font_faces` also asks `HtmlView::get_live_views()` (`collect_font_faces`). `EditorHtmlLanguage::poll_external_edits` (2 s timer) stats the indexed files and rescans on a change or removal. `EditorStylesheetColors::variables_changed` fires on any variable or `@font-face` change (`changed` is colours only), and `StylesheetLinkEditor` follows it. Trap: a signal that means "a colour group changed" is not "the index changed".

## Theme sheet leftovers: StyleBoxCss, resolve reuse, export speed (tasks 353, 326, 328)

`theme/style_box_css.{h,cpp}`: `StyleBoxCss` is a StyleBox of a StyleBoxFlat (`fill`: colour; `outline`: border) and meshes, made by `make_stylebox` (`css_box`) when a rule has an inset or second shadow, or an image or gradient on a shaped box. `build_meshes(rect, part, out)` is the geometry (part 0 outer shadows, 1 layers, 2 inner shadows) that `draw()` hands to `canvas_item_add_triangle_array`, and what the tests check. Every contour has 4x9 points so two can always be joined; a shadow is eight rings whose alpha follows a logistic stand-in for the Gaussian edge (sigma = blur/2). An outer shadow is cut out of the border box (Sutherland-Hodgman, subtracting a convex contour) when the background is not opaque; inner shadows are clipped to the padding box. It uses no material because a canvas item has one and the Control owns it, so the HTML painter's data-texture shader cannot be used from a StyleBox. `ThemeStylesheet::collect_warnings` (a mutex-guarded map keyed by the sheet's ObjectID, read only for sheets still alive) feeds `HtmlCodeProblems::_theme_sheet_problems` (`css.theme-sheet`); the watch on the sheet's resource holds an ObjectID, never a Ref (a held Ref kept the cache entry and broke reloads).

`SheetResolve` (per target: items, variation, own warnings; the fingerprint of the text and environment; the overrides) is kept on the sheet in `CssStyleSheet::theme_cache` (never in a static: it holds resources). `_prepare_reuse` builds on it only when the fingerprint matches and an override changed; a reload with nothing changed reads everything. `Resolver::affected_targets` closes the changed variables over custom properties made from them, then classifies each rule that uses one by its selectors' subjects (a theme type, a class a variation names, a non-theme type reaches nothing; `:root`, `*`, html/body, `:is()`/`:not()`, nesting reach everything). A custom property only read through `var()` is not a use by itself unless it is `--godot-*` or `--Type-item`. `Target::reused` skips the stand-ins and evaluation; the cached items, variation and own warnings are put back. `add_item` uses a hash index. `StylesheetLinks::get_link_through(owner, target, property, &key)` finds a link a node holds for a sub-resource's property; the inspector asks every EditorInspector above the row.

`ThemeToStylesheet::convert` formats the sheet with `lang_format` (`Options::format`). `MediaEnvironment::allow_hdr_colors` and `StyleContext::allow_hdr_colors` are set only by the Theme resolver: `color(srgb ...)` keeps channels above 1 there. The exporter keeps each asset it wrote, read back once (`saved_assets`), because a resource nobody holds leaves the cache and every importer round read every file again (195 of 210 s on the editor's theme); a FontVariation of an unfiled FontFile saves the file once (`<hint>-base.res`) and a copy of the variation refers to it.

## Hover words for every keyword, media queries and scripts (task 317)

`lang_docs_data.h` gains 288 keyword rows (`ValueRow`, one per group of properties) and `media_value_rows`/`media_word_rows`, served by `LangDocs::get_media_value()` and `get_media_word()`. `lang_hover.cpp` has `media_prelude_card()`, which reads the feature before the colon for a value and is used by both the keyword and the generic path in an `@media`/`@container`/`@import` prelude, plus `script_text_card()`. New kinds: `LANG_HOVER_MEDIA_VALUE`, `LANG_HOVER_MEDIA_WORD`, `LANG_HOVER_SCRIPT_TEXT`. Media features without a docs row fall back to `LangMedia::find_feature()`. A test counts the keywords without words and fails above 9. The quick documentation shortcut is Ctrl+F1.

## The formatter held to Rider (task 318)

`webgpu_tests/html_rider_format/` (README in `run.sh`'s header) compares every `inputs/<group>/<file>` with `rider/`, recorded by `record.sh` through the plugin repo's `HtmlRiderReferenceTest`; `inputs/known/` lists the differences on purpose. Ranges: `LangFormatResult::pieces` (`LangFormatPiece`) replaces `merge_*`; each merged line range is a piece; `_range_indent_shift()` moves a piece by the columns its holder's line differs between text and layout; in `.css` a piece starts at the gap before it. `CssFormatter`: `keep_spacing` (`@supports`, `@container`), `at_media`, `grid_template`, `selector_parens`, `closing_blank`, `p_keyframes`, `_range_op`. `HtmlFormatter`: `last_tag_wrapped` and `is_rider_inline_tag()`; own-line attributes at `p_level + 2`. `_emit_script` reindents through `emit_comment` unless the text holds a backtick or a backslash-newline. `css_blank_lines_between_rules_min` defaults to 1.

## Emmet filters, CSS at-rules and wrap, surround with template (task 319)

`lang_emmet.cpp`: `split_filters()` (a `|` outside brackets, braces and quotes), `apply_bem()`, `apply_comments()` (the comment node is an `own_line` text node), `LOREM_LANGUAGES`, `CSS_AT_RULES` and `css_block_snippet()` (`[[words]]` is a stop with selected text, `|` an empty stop, `{BODY}` the block's body or the wrapped text); `lang_emmet_expand_css(abbr, options, wrap)`. `lang_snippet.*`: `lang_templates_layer()`, the `$SELECTION$` multi-line indent, four `wrap*` built-in templates. `html_code_snippets.*`: `get_editor_templates_path()` (cache keyed on both files' modification times); `surround_with_template()` and `open_surround_prompt()` (the prompt is shared with Wrap, `surround_mode`); `is_emmet_tab_enabled()` and `set_emmet_tab_override()`; `_open_keystroke()`, `_close_keystroke()` and `_close_keystroke_later()` (a complex operation opened before a key that edits a field with mirrors, closed once the mirrors are written, two deferred hops). At-rule abbreviations expand even where no live template is offered (`at_rule_only` in `_expand_at_caret`).

## Project index patches and contrast across linked sheets (tasks 349, 369)

`ProjectIndexSnapshot`'s symbol tables and `StylesheetVariableIndex::by_name` are `CowShardedMap`s (`style/cow_sharded_map.h`, 1,024 shards, reference counted, copy on write): a snapshot shares every shard it does not touch; one thread writes a map copy at a time. `StylesheetVariableIndex::set_file` on a file already in the index diffs old and new declarations by name, rule, scope and value (not position) and records changed names; `resolve()` re-resolves those names and every declaration that reads one, to any depth (reader closure over any `--name` identifier in a value), and nothing else. A file added or removed, or `clear()`, makes `resolve()` resolve all of it. `ProjectIndex::_apply` replaces a file's sheets in place. A patch at 9,000 custom properties went from about 27 ms to about 1 ms; a random-edit test checks the patched index equals a fresh one.

`lang_find_sheet_links(doc)` lists the sheets an HTML page pulls in (`<link rel="stylesheet">` for all/screen, plain `@import` of a `.css` in a `<style>`; not followed further). `lang_find_cascade_contrast_problems(doc, colors, known, linked, max_elements)` builds candidates from the page's `<style>` sheets and the linked ones in cascade order (page position, an `@import` before its importing sheet); a candidate may sit in `@media` rules. Each environment of {default 1280 light, dark, narrow 390x844} keeps the candidates whose media conditions match and runs the element walk; an environment whose candidate set equals the default's is skipped. A pair is reported once per text colour, in the first environment where it fails. A text colour from a linked file is reported on the link's href (a range must lie in the page), naming file, line and rule. `@supports`, `@container`, `@layer` and `@scope` rules are skipped.

## Colour and tag-name editing leftovers (tasks 350, 310, 352)

The project index keeps an unsaved editor buffer per owner (the code editor's instance id: `update_buffer_document(doc, unsaved, owner)`, `forget_buffer(path, owner)`). The newest one is the index's, and when an editor lets go the previous owner's text takes over; with none left the file's own text returns at the next scan. `EditorStylesheetColors::find_colors_in_value` lists every colour of a declaration value (capped at 8); the Styles pane makes one swatch for each, and a pick writes through that swatch's range.

`HtmlCodeColors` resolves a `var()` swatch to the declaration that holds the colour (`StylesheetVariableIndex::find_variable`, following `var(--other)` aliases). A pick writes the new value in the notation the declaration used, through the code edit's own text for this file and `HtmlUIStyleFiles::write_text` for another; Shift+click (`open_picker(..., p_replace_use)`) replaces the use. `lang_find_cascade_contrast_problems` gives each element of an HTML page the winning `color` and the nearest opaque background from the page's top-level style rules (conditional at-rules skipped, 4000 element cap) and warns at the winning text colour, once per colour; a pair inside one rule stays the per-rule check's.

`HtmlCodeEditor::_handle_key` sends `ui_paste` (when the clipboard is one name) and `ui_cut` (a selection inside a tag name) through the same `lang_replace_in_tag_name` as typing. IME commits arrive as key events and so already follow it. In the Rider plugin, `HtmlUiComponentGoto.kt` (a `GotoDeclarationHandler`) opens `<tag>.html` for a component tag, because Rider resolves a Web-Types tag to the symbol itself and never asks the language server.

## Editor tooling leftovers: @media lint, debug draws through layers, error list, invalid declarations, Computed grouping, forced state (tasks 222, 336, 341)

`CssWarning::UNKNOWN_MEDIA_FEATURE` (`unknown_media_feature`, `css.unknown-media-feature`) and `css_media_query_problems()` in `style/style_media.cpp`: the cascade's own evaluator runs with a problem sink over every part of a comma list (unknown feature, `min-`/`max-` on a keyword feature, a value the feature does not take, unknown function); the debugger lint and the code editor's underlines both read it. `paint_layer_map_rect()` and `paint_map_to_view()` (`paint/paint_debug.*`) map a rect through the op's own layer and every enclosing layer and clip (viewport layers through their own transform, projected planes by their quad's bounds); `compute_overdraw` and paint flashing (`CanvasPainter::Stats::repainted_ops`) use them. `HtmlCodeProblems` drives the script editor's `CodeTextEditor` error and warning counts and first error, and its show_errors_panel/show_warnings_panel signals open the problem list; the in-editor badge is hidden while the status bar shows counts (it remains for notes and hints).

`get_matched_declarations` entries may be `invalid` with `invalid_reason` (`css_declaration_invalid_reason()`); the Styles pane strikes them with an `InvalidMark`, and computed traces, rule picking and new-rule scoring ignore them. `ComputedModel::Options{show_all, group, sort}` and `category_of()` (Layout, Text, Appearance, Animation, Other); overridden traces are struck by Tree custom cells. `HtmlView::sheet_overrides` keeps a `<link>` sheet's edited text per file, valid while the file's mtime is unchanged and cleared on a real page load, so game-side edits survive a sheet rebuild.

`HtmlView.set_forced_state(element, hover, active, focus)` / `get_forced_state()`: hover and active also go on the ancestors, focus-within on the ancestors for focus; `tooling.forced` is re-asserted at step 0 of each update from the real hover, active and focus state, so letting go leaves a really hovered element hovered. The Styles pane's `:hov` menu emits `forced_state_changed(hover, active, focus)`; selecting another element lets go. Tab and Shift+Tab in `HtmlUIBoxModel::_editor_gui_input` commit a field and open the next or previous one.

## Names across files, quick fixes across files, language server leftovers (tasks 315, 316, 322)

`lang_can_rename_kind` now allows components, handlers, models and members. `LangRenamePlan` gained `file_renames` and `LangRenameSite::in_script`. `get_rename_edits` pools MODEL with MEMBER and adds the declaring script's own uses (`lang_find_script_name_uses`, `lang_script_refs.*`, a line scan, not a GDScript parse: it skips comments, strings, `$Node` paths and `other.x`, so the preview marks those rows). It quotes a font family that needs it. `lang_find_tag_pair` and `lang_plan_tag_pair_rename` serve the tag pair. `HtmlCodeNavigation::attach_script` serves script texts (attached on `editor_script_changed`). `TextEditorBase` text commands `go_to_declaration`, `find_usages` and `rename` (`has_text_command`/`run_text_command`, moved up from `TextEditor`) fill the Go To, Edit and context menus. `LangQuickFix::file_edits` (`LangFileEdit`) is the multi-file fix, applied by `HtmlNavigation::apply_file_edits`, which checks each file still holds the indexed text. `ProjectIndexSnapshot::get_own_script` is a component's own script, else the first script of a scene that shows the page. `ProjectIndexSnapshot::is_named_by_script` also matches run-time prefixes and suffixes (`"btn-" + kind`) and reads scene values and `<script>` strings (`lang_scan_string_words`). `css.missing-file` and `html.missing-file` (`LangProblemOptions::missing_files`, setting `html_ui/editor/problems/missing_files`); `HtmlCodeProblems` has a gutter with the worst severity per line. `lang_server.cpp` calls `lang_complete`, `LangHover`, `lang_format`, `lang_quick_fixes` and `lang_collect_goto_entries`; a component rename answers `documentChanges` with a `rename` resource operation only when the client announces it. Tests: `[HtmlUI][Navigation][Names]`, `[HtmlUI][Problems][Files]`, `[HtmlUI][LanguageServer]`, `tests/html_name_navigation/run.sh`.

## Styles pane value editors, layout overlay details, inline source, cross-file quick fixes, semantic tokens (tasks 341, 364)

`editor/value_editors.*` (pure, no scene types): `ValueEditors::find(property, value)` returns the parts of a value an editor reads (`Span{kind, begin, end}`, only those that parse), with `parse_*`/`format_*` for angles (deg/rad/grad/turn), shadows (`Length{value, unit}` so a unit is kept), easings (keyword bezier or `steps()`; a bezier on a preset is written as the keyword) and gradients (`Gradient{function, prelude, stops}`; percent positions only, a second position kept as text; `resolved_positions()` fills gaps as the page does). `editor/html_ui_value_editors.*`: `HtmlUIAngleDial`, `HtmlUIEasingCurve`, `HtmlUIGradientBar` and `HtmlUIValueEditorPopup` (`edit(kind, property, text, file)`, signal `value_changed(text)`, written when a drag ends). `HtmlUIStylesPane` keeps one popup, targets a declaration by rule key and property and the part by its index in `find()`, and writes through `_commit_value`. `LayoutModel`: `grid_geometry(..., justify, align, rtl, columns_specified, rows_specified)` (space-* distribution, an RTL axis mirrored across the content box, `LayoutGridTrack::label` from `track_labels()`), `flex_geometry(..., items, rtl)` (`LayoutFlexItem::order` and `base_main`, `LayoutFlexGeometry::arrows`). `HtmlUIBoxModel` says `layer_hovered(layer)` (0 margin .. 3 content) and `HtmlUIOverlay::set_highlight_layer()` paints that layer. The debugger's `force_state [view, node, hover, active, focus]` message calls `HtmlView::set_forced_node_state()`. `_set_document` registers a sheet opened as Source in `change_originals`, and `_preview_timeout` ends in `_reload_preview()`, which refreshes the Changes tab.

Inline source: `HtmlUIEditor::inline_path` (`<scene dir>/inline.html`) is the page's path while a built-in HtmlDocument is open; `_write_file()` for that path calls `_write_inline()` (`set_source` plus `EditorUndoRedoManager::set_history_as_unsaved`), and the document's `changed` signal feeds `_inline_document_changed()` (ignored when the text is the editor's own). `Fixer::add_text_in_linked_sheets()` and `root_declaration_edit()` make the variable and `@keyframes` fixes that write into linked sheets. `LangServer::_semantic_tokens` maps `LangTokenKind` to a legend of 13 LSP types plus `declaration` (full and range, UTF-16 delta encoding). `ProjectIndexConfig::res_root` and `ProjectIndexSnapshot::resolve_res()` let an index keyed by absolute paths (the server) match `res://` path uses; empty in the editor.

## Ellipsis keeps the cut pieces (task 348)

`Piece::hidden` marks a piece of an ellipsized line that the cut took. It stays in `pieces` at its natural x, counts in no width (`used`, alignment, justification) and takes part in the line's metrics. For a left-to-right paragraph without bidi, `cut_logical` marks every text, atomic and edge piece after the cut. The right-to-left visual path marks those before the boundary and places them left of the shown text, back from where the cut piece would begin. `Piece::cut_lo` and `cut_hi` restore a piece the cut left nothing of. Hidden text goes to `Box::hidden_text` (`after` is how many `text_fragments` precede it). It is never painted, hit or selected. `shift_subtree`, the frame mapping and multicol move it, and `LayoutTree::dump()` reports it in line order. A hidden inline-block is laid out and placed, with `position_hidden` set so it is not painted or hit. Line-clamp lines and left-to-right lines with bidi still drop what is cut.

## Anchors past the containing block's edge, two-axis flips (task 357)

`AnchorSession::area_excess_lo` and `area_excess_hi` hold, per axis, how far the position-area cell's edges lie outside the grid lines clamped into the containing block. `place()` uses the unclamped cell, and keeps the box inside the containing block widened to reach the cell (`cb_hi = max(cb_hi, range_lo)`, `cb_lo = min(cb_lo, range_hi)`), so a box beside an anchor that passes the edge hangs flush with the anchor. `FlipCtx::keywords_vertical` and `keywords_horizontal` are the axes the option's `flip-block` and `flip-inline` mirror `anchor()` sides on, in the containing block's mode, over the whole option. `flip_style` receives them, so a moved inset's keywords follow every tactic of the option, not only the one that moved the inset.

## Upright Latin advance and vertical-lr leading (task 342)

`upright_glyph_advance()` falls back to round(ascent) + round(descent), measured at 1000 and scaled (unhinted metrics are linear). In vertical-lr, `leaded_extents` always gives the half-leading's floor to the over side (the frame's bottom), including central-baseline lines. Open: form controls in vertical modes (task 360). `vert_valign` (vertical-lr sup/sub) matches Chrome exactly now and no longer carries a tolerance (task 394).

## Forms, containment, find and paint-order leftovers (tasks 355, 356, 357 and 348 fixes)

`font_control_char_width` is the average character width at the size, rounded only when its fraction is 0.5 or more, with no 1/64 px quantising. `measure_font_metrics` takes ascent and descent from the font's hhea (`font_vertical_em`, cached beside the line gap) when they agree with the text server's to a unit, so `line-height: normal` rounds exact values. An atomic inline flex or grid box keeps its first baseline even when it scrolls (`measure_atomic`); only a block container's last line gives way to the margin edge. `SelectorParser::user_action_only` rejects, after a `-webkit-` part other than the resizer, any pseudo-class that is not user-action, and functional ones whose argument is not made of them (Chrome 159 drops such rules). The base-select UA rules set `white-space: normal`, un-clip `::-godot-select-line` and `::-godot-select-text`, and stretch `::picker-icon` with `top: 0.5lh` for the glyph.

`CounterScope::push_isolated_frame()` saves the stack and starts an empty one, and `pop_frame()` restores it; `build_children` wraps its work in one for an element with style containment (`counters_contained`: `contain | used_contain()` has `CONTAIN_STYLE`, not `display: contents`). `counters_apply(..., p_contained)` skips `counter-reset` and a list's implicit reset for the element itself; its `::before` and `::after` are built outside the scope. `table_layout` sets a table's first baseline to the lowest bottom of the content box of the first row's rowspan-1 cells. Find folds each character (`FIND_FOLD_TABLE` in `find_fold_table.inc`, then `TextServer::strip_diacritics()`, ß as ss, lower case) and keeps a folded-to-original index map; case-sensitive find keeps accents.

`DisplayListBuilder`: `own_outlines` is true for a stacking context or any positioned box; its outlines are flushed before its z-index 0 and positive layers (when it does not clip) or at its end, so an outline paints with its element as in Chrome. `inline_layout` `emit()` cuts a fragment's shaped text at `shaped_end()`, which leaves out trailing spaces standing between two strong characters of one direction other than the paragraph's (so bidi rule L1 does not move them); the rectangle keeps their width.

## Date field widths, details, find in form values, ::search-text, quotes (tasks 272, 368)

Date and time fields: `FormControls::_sync_datetime` writes `data-godot-widest` (the strings a field must have room for) on each field part. `datetime_edit_slack()` in `layout/box_tree.cpp` measures them in the field's font (Skia's 26.6 size), sums fields, their padding and the separators, rounds the sum up (tolerance 0.08 px) and pads the end of `::-webkit-datetime-edit` with the room the shown values leave. Skia's 26.6 font size (`floor(size*64)/64`) is also used for the textarea cols width and the `ch` unit. A `<details>` with no `<summary>` gets an anonymous list-item box with a disclosure marker and the text "Details" (`build_children_in_scope`). A textarea's rows use its computed line-height.

Find in page (`view/html_view_find.cpp`) streams a text field's or textarea's `FormControls::find_text()` (the shaped string, the placeholder while it shows, never a password) as a segment whose box is the control; `FormControls::_paint_text` paints each range from the lines' shaped selections behind the text. `::search-text` and `::search-text:current` are pseudo-elements (`PSEUDO_ELEMENT_SEARCH_TEXT`, `_CURRENT`); `find_match_background()` and `find_match_color()` in `paint/display_list_builder.cpp` read them and fall back to Chrome's yellow and orange. Quotes: `ContentItem::OPEN_QUOTE`, `CLOSE_QUOTE`, `NO_OPEN_QUOTE`, `NO_CLOSE_QUOTE` resolve in `evaluate_content` through `quote_text()` with `FlowCtx::quote_depth` (open uses its depth's pair, the last pair deeper, then deepens; close lessens first and shows nothing at 0); `build_children` restores the depth after a `contain: style` element. `ComputedStyle::quotes_mode` is 0 auto, 1 none, 2 pairs; `auto_quotes()` holds the language table, measured in Chrome 159.

## Form controls in vertical writing modes (task 360)

A text field, textarea, input button, select and button take the page's `writing-mode` (the UA rule that forced `horizontal-tb` on them is gone; only `progress`, `meter`, `input[type=range]` and `input[type=color]` keep it, their parts being drawn horizontally). The UA paddings are logical (`padding-block: 1px; padding-inline: 2px`), the select's sizer is `block-size: 0` and its text part has `margin-inline-start`, and `box_tree.cpp` gives a control's intrinsic size in its own (inline, block) axes, swapped for a vertical one so that `transpose_intrinsics()` turns it into the frame's.

The form code works in the control's own frame. `FormControls::State::flow` is `Box::frame`; `to_logical` maps the page to a box-relative frame (box origin, then `physical_to_frame()`), `to_page` is its inverse; both are identity for a horizontal control, which keeps page coordinates as before. `_build_text()` measures `content`, `lines`, `selection_rects`, `ime_rects`, `caret_rect` and the ellipsis clips in that frame, and at its end maps each `TextFragment` (`rect`, baseline, `flow`, `baseline_x`, `alpha_baseline`, `central = false`, sideways glyphs) the way `map_frame_subtree()` maps the ones layout makes. In vertical-lr the half-leading's floor goes to the frame's bottom (the page's right), as in `inline_layout.cpp`. `_paint_text()` maps every rectangle it emits through `to_page` (`R()`); a pointer position goes through `to_logical` in `_index_at()` (`_index_at_frame()` takes a frame point); the arrow keys go through `to_logical.vec()` first (along the line is up and down, across the lines left and right; a number field's up and down keep stepping); `_update_ime_position()`, `get_text_access()` and `preedit_underlines()` map back to the page. Not done: upright (CJK) glyphs in a field (every glyph is sideways), the number spin button and the search clear button (hidden in a vertical field), range, progress, meter and colour (horizontal), the date fields' text and calendar icon, list boxes, the select popup (horizontal).

Atomic inlines on a central baseline (vertical `mixed`) sit by the middle of their border box when they are form controls (`input`, `select`, `button`, Chrome with a margin on one side only) and by the middle of their margin box otherwise (a text area, an image, an inline-block).

New selector pseudo-classes for the UA sheet: `:-godot-vertical` (a pseudo-element or part whose originating element has a vertical writing mode, decided by the style engine like `:-godot-native`, `native_mask` bit 16) and `:-godot-vertical-lr` (bit 32). The select's arrow (`::picker-icon` and its strokes) and the checkbox and radio mark use them: Chrome turns the arrow with the text, a quarter clockwise in vertical-rl (it points left) and reflected in vertical-lr (it points right).

A textarea breaks its lines at words (`BREAK_ADAPTIVE`, was `BREAK_GRAPHEME_BOUND`, which broke inside words). `FormControls::fit_parts()` sizes the select sizer with `inline-size` and a list box's rows with `block-size`.

## Quotes language, date and time fields follow the locale (tasks 368, 272)

`quotes: auto` uses the language of the quote's parent when the element is a `<q>` (Chrome ignores a `<q>`'s own `lang`), the element's own otherwise. The fields of `date`, `time`, `datetime-local`, `month` and `week` follow the operating system's locale, as Chrome follows its own (`date_style()` in `view/form_pickers.cpp`: order month-day-year, day-month-year or year-month-day, the separator, a 24-hour clock without an AM/PM field except for en-US, en-PH, hi, ar, ko and fil, and am/pm in lower case for other Englishes). Chrome treats every English other than en-US as en-GB (en-AU gives dd/mm/yyyy and 24-hour times). `FormControls::set_datetime_locale_override()` (tests) and the `GODOT_HTML_UI_LOCALE` environment variable (the parity and pixel `run.sh` set it to `en_US`, which the Chrome references are made with) override the locale. Not done: the field placeholders (dd, mm, yyyy) and `Week` in other languages.

## Locale number data and fragmented table rows (tasks 361, 272)

**Numbers and percentages.** `LocaleFormat::format_number()` and `format_percent()` (`view/html_locale_format.cpp`) no longer carry
hand-written separator rules. They read `NumberLocaleData` rows from `view/html_locale_number_data.h`, generated by
`tools/gen_number_data.mjs` from Chrome's `Intl.NumberFormat` (run it through Playwright with `PLAYWRIGHT_DIR`, as
`gen_currency_data.mjs`; Node's ICU differs). A row holds the group and decimal separators, the code point of the digit zero, the
minimum grouping (`min_group`: 0 groups 1,234; 1 groups from 12,345; 2 never), the size of the second group for a number and for a
percentage (Indian grouping), and three patterns with `#` for the number: negative number, positive percentage, negative percentage
(so the Arabic and Hebrew bidi marks, the Turkish `%25` and the Persian minus come from data). Lookup: full tag (`de_ch`), then the
language, then English. A locale equal to its language is left out of the table. A bare language writes what Chrome writes for the
bare tag. Test: `tests/test_html_ui_leftovers361.h`; the generator was checked against 5,335 Chrome cases over 100 locales.
Currency still uses its own table (`html_locale_currency_data.h`).

**Date and time field widths.** A field's room is the widest of its placeholder and its largest value (`widest_candidates()` in
`view/form_pickers.cpp`); the smallest value ("000001") is no longer a candidate, it made bold faces 1 to 2 px too wide.

**Table rows cut by a column.** Chrome 159 aligns the cells of a table row that a column break cuts through to the top, whatever
`vertical-align` says. `MulticolState::mark_cut_rows()` (`layout/multicol_layout.cpp`) sets `Box::frag_top` on the cells of every row
the chosen column starts pass through (and clears it elsewhere); `layout_multicol()` then lays the run out a second time, once, when a
mark changed, and `layout_table()` treats a marked cell as `vertical-align: top` (also for the row's baseline). Fixtures:
`multicol_table_valign`, `multicol_clone_bands` (flex, grid and display:table bands with `box-decoration-break: clone` already matched).

**List boxes.** `select::-godot-select-list` is `overflow: hidden scroll` (Chrome always shows the track, even when the options fit)
and inherits `scrollbar-width` and `scrollbar-color` from the select; a disabled list box keeps a white field and a pale edge.
Pixel fixtures `sb_form_listbox` (classic bars) and `form_details_marker`.

Known gaps: a table with `width: 100%` and padding or a border inside columns is laid out 393 to 600 px wide (Chrome clamps to the
column); the table box keeps the trailing border-spacing that Chrome drops in columns; `datetime-local` with am/pm in proportional
fonts is 0.5 to 3 px narrower than Chrome; an author `overflow` on a list box select does not reach its list part.

## Lottie round 2: culling, dotLottie, old colours (task 258)

`MediaHost::tick` rasterises an animation only while `_lottie_on_screen()` (the content-visibility test `_cv_on_screen`, margin half a view) holds; the clock always advances. `view/dotlottie.*` (`DotLottie::read`, needs `MODULE_ZIP_ENABLED`) turns a `.lottie` (manifest version 1 `animations/` + `images/`, version 2 `a/` + `i/`) into plain JSON with image files embedded as data URIs; `media_is_lottie_path()` accepts `.lottie`. `view/lottie_json.*`: `LottieJson::stringify()` puts integers back after Godot's JSON writes `2.0`, and `normalise_legacy_colours()` is lottie-web's `checkColors` (version below 4.1.9: colours 0..255 become 0..1), called from `LottiePlayer::load`, which parses a file only when its first string `"v"` is that old. ThorVG patch 0003 skips glyph children that are not groups of paths (it cast a fill to a path and crashed). Known: merge paths (`mm`) are skipped by ThorVG 1.1.3 (adrock frame 100 is 21% off); no LottieTexture outside HtmlView; named-font text layers are not drawn.

`html_ui_emoji_font` (332, checked in 358): `tests/emoji_web/run.mjs` exports a page of emoji with a given nothreads web template and counts coloured pixels in real-GPU Chrome; the face adds 10 MB to the template (zip 15.4 to 25.4 MB, wasm 47.6 to 58.4 MB). UI kit `hud.set_hotbar` icons (321): a value containing `/` is an `<img>`, otherwise text; `name` is the aria-label.

## Typewriter, scrollbar and clip leftovers (tasks 351, 346, 239, kit goldens)

Text effect roots are keyed by `NodeId`; for a `::before` or `::after` the key is the node with `ROOT_KEY_BEFORE` or `ROOT_KEY_AFTER` set (`root_key_node()` gives the element). `sync()` also scans pseudo boxes (`pseudo_box` maps key to box); `_style_of_root`, `_alive` and `_queue` take keys, and events and sounds go to the element. `Walk::add_generated` records a typewriter pseudo-element as a `Delegate` run when the owner has a typewriter, and an effect-only element or pseudo-element as an `effect_runs` entry (outermost typewriter only). `TextFx::tick` sets the effect root's `elapsed` after the typewriters have advanced (`clock_parent`, `clock_start`; `elapsed = typewriter.elapsed - revealed_at[start]`, 0 until revealed); `_restart` resets them. `add_pause` drops a wait while `nested_depth > 0`; waits at grapheme 0 are valid.

Scrollbar bars shorter than the arrow table (vertical under 8, horizontal under 14) take explicit row sizes from `scrollbar_tiny_arrow()` in `html_view_scroll.cpp`, read from the `sb_tiny_bars*` fixtures: `ScrollbarArrow::sizes`/`size_count` (in bar order; `tip` is 0), start and end differ at 12 and 13 px horizontal, and `shift` handles a thin 4 or 5 px bar's rounding. A pressed tiny arrow keeps all its rows. The overlay thumb with `scrollbar-color` uses `palette(st).hover` when hot or active.

The CLIP_ONLY mask shader (`mask_shader_code`) un-premultiplies the group's picture and multiplies its alpha by the shape's coverage, so a transparent child stays transparent (fixture `clip_transparent_box`; this was the cause of the UI kit's black inventory tabs).

`GDScriptFormatter::convert` (`.gd` to `.gdb`): a block end followed by a `#` comment on its line puts `\n}` after the comment instead of ` }` before it, unless `keep_lines`.

## LottieTexture, dotLottie themes and manifest, legacy closed paths (tasks 362, 258, 367)

`LottieTexture` (view/lottie_texture.*) is a Texture2D over `LottiePlayer` for use outside HtmlView: it keeps one RID through size and file changes (`LottiePlayer::set_keep_texture`), follows SceneTree `process_frame` while playing (`advance()` for manual clocks), and emits `looped` and `finished`. `DotLottie::read` fills `Info` (manifest autoplay, loop, speed, direction, bounce, initial theme, themes as slot JSON, state machine count); `DotLottie::theme_to_slots` converts theme rules (Color, Scalar, Vector; values or keyframes; filtered by animation id); `LottieRenderer::set_slots` (modules/svg) applies them through ThorVG's `gen`/`apply`. `MediaHost` uses them for `<lottie>` (`theme` attribute, `"none"` for no theme; manifest autoplay, loop and speed are defaults when the element has no attribute). State machines are not played (they would need the `s/` JSON, a runtime over the player, input and pointer hit-testing on layers). `LottieJson::normalise_legacy_colours` also closes paths for files below 4.4.18 (shape `closed`, mask `cl`), like lottie-web's `checkShapes`.

Test isolation: the GDScript test runner's `init_language()` points `res://` at `modules/gdscript/tests/scripts`; `finish_language()` now restores the previous resource path (`TestProjectSettingsInternalsAccessor`), since `ProjectSettings::setup()` keeps a `res://` it already has and every later test reading `res://modules/...` loaded nothing.

## Theme sheet web check: a moving runtime variable in a real export (task 365)

`modules/html_ui/tests/theme_stylesheet/export.sh` exports `examples/theme_stylesheet` with the worktree's editor and the nothreads WebGPU template and runs it in real-GPU Chrome on Xvfb (`export_check.mjs`). With `RUNVAR=1` it appends `runvar_addendum.gd` to the project's `main.gd`: after 30 frames of settling the page holds still for 60 frames, then moves `--surface-hi` with `Theme.set_stylesheet_variable_override()` every frame for 120 frames (task 326's incremental re-resolve) and prints `RUNVAR still_ms=... moving_ms=...`; the check expects the plain button's pixel to end on the last value (#cc3399). Run on 2026-12-13 at hu-pkgF: all checks pass, 28.4 ms a frame still and 41.0 ms with the variable moving (Xvfb, other builds running). Threads and dlink templates were not built (only the nothreads release is allowed in a worker), the `:not()` guards for incomplete types in the theme export (a redesign of the tier rules) and the shutdown timer error (never reproduced) are not done.

## dotLottie state machines, play modes, more theme rules (task 375)

`view/dotlottie_state_machine.*` ports dotlottie-rs 0.1.x's state machine (states, instant and tweened transitions, Numeric/String/Boolean/Event inputs with guards, the 17 actions, pointer and completion interactions, the same load-time refusals, an InfiniteLoop stop after 20 cycles) over `LottiePlayer`. It is not tied to `HtmlView`: a host calls `tick()` in place of `LottiePlayer::advance()`, calls `post_pointer()` with texture pixels and drains `take_events()`. `MediaHost` is the host for `<lottie>` (the `state-machine` attribute, `HtmlElement.state_machine_*`, the `lottie_pointer()` hook in `_fire_mouse`, the `statemachine*` events carrying `HtmlEvent.message/input_name/old_value/new_value`); `LottieTexture` is the host for the texture. Pointer hit tests are ThorVG's oriented layer boxes (`LottieRenderer::get_layer_obb`, in the texture's pixels); tweens use `LottieAnimation::tween` through `LottiePlayer::start_tween`. `LottiePlayer` has forward/reverse/bounce/reverse-bounce and `loop_count`; `autoplay="false"`/`loop="false"` override a manifest. `MediaProvider::get_lottie_texture` takes the draw rect so a view position maps to picture pixels. Theme rules take Gradient, Text and Image (data URI) slots, and dotLottie keyframes are converted to Lottie's `{t, s, i, o, ti, to, h}`. Held to dotlottie-web by `tests/lottie/state_machine_*` (7 scenarios replayed in Chrome and here).

## Lottie leftovers: fonts, merge paths, state machine extras, pointer through transforms (task 377)

**Named-font and file-font text layers.** `thirdparty/thorvg/src/loaders/sfnt` (TrueType only) is now built with the `lottie` option, so ThorVG's `Text` can draw a layer that has no glyph outlines. Fonts come from three places: a data URI in the font list's `fPath` (ThorVG loads it itself); a font file a dotLottie holds under `f/` (`DotLottie::Info::fonts`, by archive path and by file name, handed to `LottiePlayer::load(..., p_fonts)` and on to `LottieRenderer::load(..., p_fonts)`, which answers ThorVG's asset resolver with it; `src` is the `fPath` string or `name:<fName>`); else the fallback, DM Sans cut to ASCII (`modules/svg/lottie_fallback_font.h`, the same bytes dotlottie-rs ships, loaded as ThorVG's "default"). A font a renderer loads is keyed `lottie<ptr>:<src>`, so two animations with the same file name do not share. ThorVG patch 0004: a font `fPath` is never opened from disk (like 0002 for images); define `THORVG_LOTTIE_EXTERNAL_ASSETS` to undo both.

**Merge paths.** ThorVG patch 0005 parses `mm` (`LottieMergePath`), and `LottieBuilder` collects the shapes made after the item in a context (`mergeMode`, `mergeShapes`) and hands each shape's sub paths (one per path of the group, the one nearest the merge path first) to `tvg::LottieAnimation::mergePaths()`'s function when the context ends. `modules/svg/lottie_renderer.cpp` installs `lottie_merge_paths()` (Clipper2, curves flattened, paths made to run one way): mode 2 union, 3 the others' union minus the nearest path, 4 the nearest meets that union, 5 exclusive or (lottie-android's rule); mode 1 and a group with one path are left alone. No browser player draws `mm` (lottie-web has none, ThorVG says "not supported yet"), so the test checks the shapes by definition.

**State machine.** `PlaybackState.backgroundColor` (0xRRGGBBAA) sets `LottiePlayer::set_background()` on entry (a state without one clears it); `LottieRenderer` draws it as a rectangle under the picture. `SetTheme` goes through `DotLottieStateMachine::set_theme_setter()`; hosts lay the theme over the values the last one left (`DotLottie::merge_slots()`, as dotlottie's `setTheme()`; only "none" or "" resets) and the choice stands until the `theme` attribute (or the manifest's initial theme) changes (`MediaHost::Lottie::machine_theme`), `LottieTexture::theme` follows it. `OpenUrl`: an allowed URL (policy and press as before) is opened by `DotLottieStateMachine::open_url_message()` through `OS::shell_open` and not reported (dotlottie-web calls `window.open`); only http, https and mailto are opened, others stay a `statemachineinternal` event / `internal_message` signal; `set_url_opener()` replaces the OS in tests. `BezierPath` theme rules (`{vertices, inTangents, outTangents, closed}`, value or keyframes) become Lottie path slots. SetRandom's numbers differ from dotlottie-rs for a seed (PCG against oorandom): recorded only.

**Pointer through transforms.** `HtmlView::_visual_quad_of()` is `_visual_rect_of()`'s four corners with every transform and scroll applied; `_view_point_to_box()` inverts the square-to-quad homography, so `MediaHost::_view_to_picture()` maps a pointer on a rotated, scaled, skewed or perspective-transformed `<lottie>` to picture pixels.

Held to dotlottie-web in Chrome by `tests/lottie/state_machine_extras_*` (`SET=state_machine_extras node state_machine_reference.mjs`: events, states, pixels at probe points, recorded `window.open`) and `tests/lottie/dotlottie_reference.mjs` (text pictures, `references/dl_*.png`).

## The visual page designer (task 294)

The UI main screen can design by hand, as in Figma, on the live preview. The **Design** switch in the toolbar (`HtmlUIDesigner`,
`editor/html_ui_designer.*`) puts `HtmlUIDesignOverlay` over the preview (mouse filter PASS while on, IGNORE off, so the page behaves as before
with the switch off; wheel events pass on to the scroll container) and shows the **Design** tab (`HtmlUIDesignPane`). Three files, in this order of dependence:

- `editor/designer_patch.*` (pure): `DesignerPatch::plan(page, edits, text)` turns `DesignerEdit`s (an element's ordinal in the page's
  `get_elements()` order, its tag, id and classes, `HtmlElement.get_matched_declarations()`, and the properties it gets, a value `""` removing the
  declaration) into a `DesignerPlan`: the files that change (`DesignerWrite` old and new text, the page first), the `DesignerPlacement`s (where each
  property went: `WHERE_RULE`, `WHERE_NEW_RULE`, `WHERE_INLINE`, with a label such as `#hero in style.css`) and `describe()` ("Writes to ..."). It is built
  on `StyleModel::build_sections()`, `make_request()` and `StylePatch::compute()`, so it writes exactly what the Styles pane would. Where a property
  goes, per element and property: (1) the strongest editable rule (style attribute included) that declares it, not overridden or disabled, changes in
  place (`!important` kept); a rule that declares only a shorthand of it (`padding` for `padding-left`, `gap` for `column-gap`, `inset`, `place-*`,
  `flex-flow`, `flex`, `overflow`, `border-width`) gets the longhand added after it; (2) else a rule by `StylePatch::selector_for_element()` (id, else
  classes) in the page's sheet: the strongest rule's sheet when it is a linked file, else the first linked file beside the page, else the last linked
  one, else the page's `<style>`; a rule of that selector already in the sheet gets the declaration, else it is made; an element with no id and no class
  skips to (3); (3) the element's style attribute. Elements of one plan that would write different values of a property into one shared rule get it in their
  style attributes instead. Each element is found again by ordinal in the text the plan has so far, so several inline edits in one plan are safe. Also
  `preview_placement()` (where a property would go, for the UI), `shorthands_of()`, and the structure patches `insert()`, `move()`, `copy()`, `remove()`
  (several nodes as one patch, descendants of selected nodes left out, a move into itself refused), `inserted_offsets()` (where the start tags a patch makes
  begin in the result, so a move or paste can reselect what it made) and `can_contain(tag)`.
- `editor/designer_geometry.*` (pure): `drag()` (VisualEdit::drag plus Shift keeps the ratio on a corner, Alt grows from the centre for an element placed by offsets),
  `snap_lines()`, `snap_move()`, `guides_for()` (a guide runs over the moved box and every box on the line), `band_drag()` (padding grows toward the inside,
  margin toward the outside; Alt mirrors the opposite side, Shift writes all four as the shorthand and removes the longhands; snaps to 0 and the opposite side),
  `gap_drag()`, `gap_bars()` (the spaces between children where the boxes are as far apart as the gap says), `marquee()` (entirely inside, outermost only, never
  html or body), `drop_target()` (the deepest container under the point, between its in-flow children by flex direction, grid or inline reading order, with the indicator
  rectangle), `align()`, `distribute()`, `container_alignment()` and `container_cell()`.
- `editor/html_ui_designer.*`: the state machine. Gestures (`G_PENDING` then `G_MARQUEE`, `G_RESIZE`, `G_BAND`, `G_GAP`, `G_MOVE`, `G_REORDER`), zones (resize handles, grips,
  gap bars), the live preview (inline styles set on the live elements, cleared before the commit), drawing, keys (Delete, arrows nudge positioned elements by 1 or 10 px,
  Ctrl+D, Esc) and the Design tab's commands. A press on an element selects it (Shift toggles); a drag moves it: elements all `position: absolute` or `fixed` move by
  offsets with snapping, anything else is dragged to another place in the page (Alt copies). Palette items and DOM-tree nodes dropped on the canvas use the same drop target.

`HtmlUIEditor` changes: `selection` (every selected node, `selected_node` is the primary one the panels show; remapped by ordinal after every text change),
`pending_select_offsets`, `_set_selection()`, `set_files_text(Dictionary)` (bound, one undo step across files, the page rescanned once; `set_file_text` calls it),
`_commit_files_text()`, the DOM tree and the element palette (`ItemList`) accept and offer `{type: "html_ui_insert", html, label}`, `get_designer_state()` (bound; the windowed test).
Each gesture is one `EditorUndoRedoManager` action; the status line and the tab name where it wrote. Tests: `[Designer]` unit tests in `tests/test_html_ui_designer.h`; the windowed
`tests/html_ui_designer/run.sh` drives real drags (select, marquee, resize, Shift and Alt, move, snap guide, padding and margin grips, gap bar, align, container grid, reorder, copy,
palette insert) and checks the bytes on disk after each and after undo.

## Designer: layout presets, extract a component, the token editor (task 649)

**Layout presets.** The Design tab's "Pin to..." menu and the commands `html_ui/layout_preset_0..15` ("Pin to Top Left" ... "Fill Parent") are Control's 16
anchor presets for a page: a corner, an edge, the centre, a band along an edge or the whole parent (`DesignerGeometry::layout_preset(index, context)`, index =
vertical * 4 + horizontal, each axis start, centre, end or stretch). What an element gets depends on where it sits: an **absolute or fixed element** (or a
block child, which is made `position: absolute`, and its parent `position: relative` when that is `static`, so it pins to the parent and not the page)
gets the sides it is pinned to (`top`/`right`/`bottom`/`left`, the others taken away; `inset` when the preset fills the parent or the element already
declares `inset`); **centring** on an axis is both of its sides at 0 with `margin: auto` on that axis and `width`/`height: fit-content` for a size the author left
auto (an explicit size stays), never `left: 50%` with a `translate`, which caps a shrink-to-fit element at half its parent; a stretch takes `width` or `height` away,
and a pin that is not centring takes away the auto margins and the `fit-content` an earlier centring wrote; a **flex item** gets `align-self` across and auto
margins along the main axis (`flex-grow: 1` to stretch); a **grid item** gets `justify-self` and `align-self`. The "Make it a..." menu (commands
`html_ui/container_preset_0..5`) turns the selected element into a row, a column, a centred box or a grid of 2, 3 or 4 columns
(`DesignerGeometry::container_preset`). Both write through `DesignerPatch::plan_named()`: the same placement as every designer edit (the rule that wins the
cascade, else a rule for the element's id or class in the page's sheet), and an element with **no id and no class**, which `plan()` would give a style attribute,
is first given a class `<tag>-<n>` (the lowest not used in the page or its sheets) and the rule goes in the sheet; with no sheet to write to it keeps the style
attribute. One undo step ("Layout: Top Right (align-self and auto margins)"), selection kept.

**Extract component.** `html_ui/extract_component` (Element menus, the page's and the tree's right-click menus; no key) asks for a name and makes a
component of the selected element: `ComponentExtract::make()` (pure, `editor/component_extract.*`) returns `<tag>.html` (a `<link>` to `<tag>.css`, then the
selection's markup as written), `<tag>.css` (the rules of the sheets the page links that only the selection uses), `<tag>.gd` (`extends HtmlComponent`,
`_ready`, an empty method for each `on:` handler the markup names) and the page with the element replaced by `<tag></tag>`. A rule is the selection's when
each of its selectors names a class or id (outside any `:not()`) and none of the names is on an element outside the selection (`bind:class.x` counts as a
use); a tag-only rule, one inside an at-rule or with nested rules stays. A sheet that **another page also links** is not changed: its rules are *copied*
into the component's sheet (`ComponentSheet::shared`, found by `HtmlUIEditor`'s scan of the project's pages), so that page loses nothing; from a sheet only
this page links they are *moved*. The files go to the project's component folder (`html_ui/components/folder`, default `res://components/`, so the registry's
own scan finds the tag; `HtmlView.rescan_components()` runs after the write). `HtmlUIEditor::_commit_step()` takes the new files as a fourth argument, so the page,
the sheets and the files are one undo step and undo takes the files away. The name needs a hyphen and lower case (`ComponentExtract::check_tag`), and a file
in the folder that is there is never overwritten. Bindings in the markup still read the page's model; the status says how many. One element at a time (wrap
several in a box first).

**Token editor.** The Tokens tab of the Styles dock (`HtmlUITokensPane`, `editor/html_ui_tokens_pane.*`, reading `editor/design_tokens.*`) lists the custom
properties that `:root`, `html`, `body` and theme variants (`[data-theme=...]`, `.dark`, `.light`, `.theme-*`) of the sheets the page links declare, grouped as
Colours, Sizes and numbers, Fonts and Other, each with a colour picker, a number field with its unit, or a text field. An edit is
`DesignTokens::set_value()`, a patch of that declaration's value (`!important` and spacing kept), committed as one undo step ("Set --ink"), so the page redraws
at once. A `var(--other)` value is shown under the kind of what it names and edited as text, so an alias stays an alias. Rules inside an at-rule (a media query's
`:root`) are not listed.

**Token editor.** The Tokens tab of the Styles dock (`HtmlUITokensPane`, `editor/html_ui_tokens_pane.*`, reading `editor/design_tokens.*`) lists the custom
properties that `:root`, `html`, `body` and theme variants (`[data-theme=...]`, `.dark`, `.light`, `.theme-*`) of the sheets the page links declare, grouped as
Colours, Sizes and numbers, Fonts and Other, each with a colour picker, a number field with its unit, or a text field. An edit is
`DesignTokens::set_value()`, a patch of that declaration's value (`!important` and spacing kept), committed as one undo step ("Set --ink"), so the page redraws
at once. A `var(--other)` value is shown under the kind of what it names and edited as text, so an alias stays an alias. Rules inside an at-rule (a media query's
`:root`) are not listed.

## Designer leftovers: group resize, arrow keys in the flow, Alt-copy of offset elements (task 384)

Three gestures of the visual page designer (`editor/html_ui_designer.*`) that task 294 left out. Each is one text patch and one undo step.

**Group resize.** A selection of two or more elements (none of them `html` or `body`, none inside another) shows eight size handles on its bounds
(`HtmlUIDesigner::has_group`, `group_target`; `_zone_at()` gives them `Z_RESIZE` like a single element's). `DesignerGeometry::group_resize(items, handle,
delta, snap, threshold, keep_ratio, from_centre)` (pure, `editor/designer_geometry.*`) drags the bounds as one pseudo target (`group_target()`: the union
of the border boxes, `position: absolute` when any element is placed by offsets, so all handles work, else `static`, so only E, S and SE do, as for one
element in the flow), through `DesignerGeometry::drag()`, so Shift (keep the group's shape), Alt (from the centre) and snapping behave as for one box. Then every element
is scaled about the bounds' origin by the same factors (`sx = new.w / old.w`, `sy` likewise): new origin `B'.pos + (pos - B.pos) * s`, new size
`size * s`, whole pixels, at least 1. An element placed by offsets (absolute, fixed, relative) gets its offsets (`VisualEdit::drag(VH_MOVE)`) and then its size
(`VH_SE`), merged as `drag()`'s Alt path does; an element in the flow gets only its size. Elements that do not change get nothing. The result
(`DesignerGroupResult`: the new bounds, guides, the properties per node) goes through `DesignerPatch::plan()` like any gesture, so elements that share a rule
and get one value write it there, else each its own style attribute. The chip reads `N elements  W x H`.

**Arrow keys.** On a selection placed by offsets they nudge as before (1 px, Shift 10 px). On elements in the flow (Figma's auto layout: the key reorders) they move
one place along the way the container lays its children out (`HtmlUIDesigner::_reorder_by_key()`): left and right in a flex row, a grid or among inline boxes,
up and down in a flex column or among blocks; the other keys do nothing but say which to use. `row-reverse` and `column-reverse` swap what is earlier in the page.
The element goes before the previous in-flow neighbour or after the next (neighbours that are `position: absolute` or fixed, or not shown, are skipped);
Shift sends it to the first or last place. A selection moves as a block past the neighbour. At either end the status says "Already first/last". It is one
`DesignerPatch::move()` patch of the page; the moved elements stay selected, and the source's caret follows (`_show_selection_in_source()`), because the caret
re-selects whatever is at its place when it settles. A selection that mixes offset and flow elements is refused with a status line.

**Alt-drag of offset elements.** Alt held while dragging absolute or fixed elements (`G_MOVE`) leaves the originals where they are (they are not previewed moving;
`copy_move`, `ghost_rects` draw the copies) and, at release, `DesignerPatch::copy_with_style(html, tree, nodes, properties, offsets, error)` copies each (verbatim
markup, as `DesignerPatch::copy()`) right after the last of them and writes the new `left`/`top` (or `right`/`bottom`) of each copy into **its own style attribute**,
never a rule the original uses. The nodes must share a parent (the offsets are relative to one containing block). It returns the page text and where the copies'
start tags are, so the copies are selected afterwards; `_commit_move_copy()` commits it as one undo step ("Copy element"). The ids of a copy are the original's
(as `Duplicate` and the Alt-drag in the flow already do); the user renames them.

Plugin changes: none beyond what 294 added. Tests: `tests/test_html_ui_designer.h` (`group resize scales every box about the group's bounds`, `a copy lands after
the original with its own offsets`), `tests/html_ui_designer/run.sh` (`_group_resize`, `_arrow_keys`, `_alt_copy`: bytes on disk and one undo each).

## Crossing planes, blend on planes, static plane viewports, snapping (tasks 236, 272)

`transform_collect_planes(tree, root, planes, p_for_paint)` returns planes back to front. It uses a BSP over the planes as convex polygons in the projected space (x/w, y/w, z/w). A plane another crosses becomes several `TransformPlane` entries with the same box, each with `PlaneCut` half-planes in the box's own coordinates (`is_piece()`, `contains()`). Planes that are turned away, edge on, behind the eye, or (with `p_for_paint`) draw nothing (`transform_plane_may_paint`) take no part and come first. At most 64 planes (then depth sort); budget 3 splits per plane plus 8. Each piece is a projected `ViewportSpec` with `piece` (a polygon of the plane's coordinates, vertex z = 1 for the plane's own edge and 0 for a cut); its rect is the piece's bounding box grown by 1 px, clipped to the plane's ink rect, and `html_ui_project_quad` grows only the plane's own edges. A projected `ViewportSpec` carries `blend`: the painter makes a second projection shader (`html_ui_projection_shader_code(true)`, blend functions from `html_ui_blend_functions_code()`, `screen_texture`) and copies to the back buffer. `ViewportSpec::is_static` is set by the builder (`dynamic_marks`: a canvas, video, Lottie, or a TIME or pointer shader inside makes a plane dynamic); `CanvasPainter::Node::kids` and `vp_static` mark a static plane's viewport UPDATE_ONCE when it is new, resized, or its content hash changes. Hit testing skips a piece the point is outside. The projection shader takes one bilinear tap up to a footprint of 4 and 3x3 above. `get_transformed_bounding_rect` delegates to `_visual_rect_of` (flattening at non-preserve-3d parents, scroll, mirroring past the eye); `HtmlUITester` `get_rect`, `click` and `hover` use it; `get_node_rect` and `get_bounding_rect` stay untransformed.

`snap_box_rect` (`paint/display_list.h`) snaps gradient clip shapes, box-shadow casters and replaced pictures to whole pixels as boxes and borders already were; a shadow with no blur has a one-pixel edge with the box's coverage.

## Translucent text strokes, shader pictures, shared plane pieces, outline order (tasks 363, 366, 359)

A translucent `-webkit-text-stroke` is two PAINT_TEXT ops: the stroke-only op (`PaintOp::text_part == 1`, colour made opaque) sits inside a `group_opacity` layer at the stroke's alpha, and the other (`text_part == 2`) carries the fill, shadows, emphasis and decorations. The split is only made when `real_depth == 0` (inside another canvas group the stroke keeps round joins, since groups cannot nest). `HtmlShaderPicture` (`paint/shader_picture.{h,cpp}`) is a Texture2D over a viewport that draws a `MaterialSpec`, used for `shader()` as `mask-image` (the layer's tile), `border-image-source` (the border image area, sliced like an image) and `list-style-image` (drawn directly as a `PAINT_SHADER_IMAGE` marker). The builder asks for pictures with `shader_picture(layer, style, size, area)`, numbered in request order per build, which is how the next build finds them; `html_ui_shader_pictures_begin()` and `html_ui_shader_pictures_end(owner)` bracket a build and release the pictures it did not ask for, and the registry (strong references) is cleared at module exit by `html_ui_shader_pictures_clear()`. `DisplayListContext` has `parent_viewport` and `picture_slot`. `proj_stack` is a stack of `{outer, base, matrix}` levels; `pointer_for` unprojects through each level outermost first, so `html_pointer` follows nested 3D planes.

`ViewportSpec::share_id` and `share_user`: a plane cut into several pieces paints the first piece as the owner, whose picture is the whole plane's rect; later pieces are `paint_shared_piece()` layers with no content that the painter links to the owner's viewport texture by `share_id` (`share_owners`, re-linked after each replay; not with a filter or inside a reflection). Outlines are collected per paint layer (`own_outlines`: a stacking context or a positioned box) and flushed after `walk_inline`, before the z-order lists, inside the box's clip; a box's own outline is emitted after its clip pops, and outlines of scrolled descendants scroll with their content. `getBoundingClientRect()` through projections divides each corner by its own w whatever its sign: Chrome 159 does not clip (measured on five pages, now a regression test).

Editor singletons that tests create and delete (`EditorFileSystem`, `EditorResourcePreview`) reset their `singleton` pointer in the destructor; a dangling one crashed `HtmlCodeCompletion::attach` after the `[Editor]` GLTF tests.

## Paint leftovers: translucent stroke overlaps, packed masks with shader layers, shader border-image pieces (task 374)

`PaintOp::glyph_from` and `glyph_to` (text_part 1) give the glyph range of a stroke group. The builder (`text_stroke_glyph_runs`) starts a new group for a glyph whose grown outline box meets a glyph already in the run, so a translucent `-webkit-text-stroke` blends twice where neighbouring glyphs overlap, as Chrome. Boxes only over-split, which draws identically. The pen includes the painter's rounded letter and word spacing. Mask packing (`pack_mask_images`) treats `HtmlShaderPicture` sources as unpackable, since their pixels exist only on the GPU: they take a sampler each (budget `MAX_TEXTURES` minus reserve), and the readable images share one atlas sampler; past that, later layers are dropped with one warning. A scaled border-image piece of a shader picture is sampled half a texel inside its source rect (clamped to a quarter of the piece). `tests/shader_css/run.sh --update <names>` updates only the named goldens (bare `--update` needs `--all`).

## Incremental layout inside multicol (task 330)

A multicol container no longer turns the layout cache off. `MulticolState::place()` writes every move it makes into
`LayoutTree::mc_undo[container]` (`McUndo`: `SHIFT`, `FRAG`, `LINES`, `TEXT`, `INLINE`, `FIRST_LINE`; all relative, so a container moved
whole after it was laid out still undoes exactly). `layout_multicol()` first takes the last journal back (`mc_undo_placement()`, only when
`LayoutEngine::cache_enabled`), which leaves the content as the one tall flow at the column width that `Box::cache_cur` describes, then
lays the runs out with the cache on, so only the boxes whose inputs changed are laid out, then places again. A container with inline
content directly in it still lays out whole with the cache off (one paragraph). `FlowCtx::plan_child_rebuild()` no longer refuses an owner
inside or being a multicol container. `LayoutTree::clear()` clears the journals. Edit of one paragraph among 300 in 3 columns: 14.5 ms to
0.35 ms (one column: 0.18 ms). Tests: `[HtmlUI][Multicol] incremental layout inside columns` (scripted and random edits against a layout from
scratch, `HTML_UI_INC_SOAK=<n>` for longer runs). Not done: nested multicol continuing over outer columns, `column-span: all` on a non-child,
`grid-lanes-direction: row`, `column-rule-break` painting, `flow-tolerance: infinite` and percentages, the short table row split threshold,
forced breaks inside a band.

## Layout performance prerequisites (task 303)

- **A child added to or taken from an owner.** `Dom::append_child/insert_before/remove_child` mark the parent `DIRTY_CHILD_LIST` (bit 7,
  cleared wherever `DIRTY_LAYOUT_SELF` is) instead of `DIRTY_LAYOUT_SELF`. `layout_incremental()` takes such a node as the owner of what came
  and went (`OwnerPlan::structural`): the box of a new child is built (`CHILD_REBUILD_INSERT`), the boxes of children whose element is gone
  (`FlowCtx::find_gone_children()`, `plan_children_gone()`, `OwnerPlan::gone`) are doomed, and the siblings keep their boxes and cache. A plan
  that cannot be taken child by child (table parts, inline content, positioned, floated or list item boxes, boxes the DOM cannot account for)
  demotes the node: it is owned by its parent as before. 2,000 row `<ul>`: append 237 ms to 34 ms, remove 296 ms to 37 ms (the style pass, 10 ms,
  restyles every child when the sheet has a structural selector).
- **A resize.** `StyleEngine::set_environment()` returns whether the styles may differ. A change of only the viewport's size (and what `env()`
  reads from the view's place) restyles nothing until something styled has read them: `css_note_viewport_read()` counts vw/vh/vmin/vmax/cq-fallback
  units, media features on width, height, aspect-ratio and orientation, `env()` and `<img sizes>`; the engine sets `Impl::viewport_dependent`
  (sticky) when the count moves during `update()` or `rebuild_index()`. `HtmlView` lays out in full on a resize only when a layout chose an image
  with the size (`images_read_viewport`, `_layout_main()`). Game UI: style 10.5 ms to 0; list of 2,000 rows 278 ms to 137 ms.
- Not done: the layout of a resize is still full (9.5 ms game UI, 120 ms list); `compute_overflow`'s whole-tree `hit_ink` pass and the
  collapsed-table scan at the start of `layout_incremental()` are still O(boxes); border-collapse tables lay out in full; wasm cold layout.
  Perf rows: `[HtmlUI][Perf][LayoutPrereq]` with `HTML_UI_PERF=1`.

## HTML Reformat Code as Rider's HTML formatter does it (task 373)

`language/lang_format_html.cpp` lays HTML out the way the IntelliJ platform's HTML formatter (the one JetBrains Rider and WebStorm
share) does, byte for byte on the recorded fixtures (`webgpu_tests/html_rider_format`, which holds it to Rider's own output).
Rider's layout is not a set of rules about elements; it is a small formatting engine run over a tree of blocks, and the file is a
port of both halves, in the parts HTML uses.

- **Leaves.** Every piece of text is a leaf: a tag's `<`, its name, an attribute's name, `=` and value, `>` or `/>`, a word, an
  entity, a comment, an end tag's `</`, name and `>`, the body of a `<script>` or `<style>`. A leaf has the white space before it
  (what the source holds, and a `HfSpacing`), at most one wrap and, for an attribute name, an alignment.
- **Spacing** (`_content_spacing()` for neighbours inside an element, `_block_spacing()` between the start tag, the content and the
  end tag) is the platform's `SyntheticBlock.getSpacing()` and `XmlTagBlock.getSpacing()`, rule for rule: minimum and maximum spaces,
  minimum line feeds, whether the line breaks that are there are kept, how many blank lines are kept, whether the white space is
  read only (what a `span`, `pre` or `textarea` holds), "safe" (none is added where there was none, and it never vanishes), or
  dependent (a line break only when what the element holds already has one: an end tag after text in a block).
- **Policy** (`HtmlPolicy`): a tag is breaking (wrap type ALWAYS: a line break before it) unless it is on the inline list or on the
  "don't break if inline content" list and holds only inline tags; text and inline tags share a line; `html`, `body`, `thead`,
  `tbody` and `tfoot` do not indent their children; `body div p form h1 h2 h3` break after a tag, `br` does not.
- **The engine** (`_arrange()`, `_process_token()`) is `FormatProcessor`: for each leaf `WhiteSpace.arrangeLineFeeds()` and
  `arrangeSpaces()` are applied literally, then `WrapProcessor.processWrap()`: an ALWAYS wrap puts a line break there unless the
  white space is read only; a NORMAL wrap is a candidate, and when a later leaf runs past the right margin the walk goes back to the
  last candidate. An end tag's `</` is a candidate whose own overflow does not break (observed against Rider; the platform's source
  says otherwise for elements with no elements in them).
- **Indentation.** A leaf that starts a line is its own indent (one level for the content of an element that indents, 0 for an end
  tag, the continuation indent for an attribute) from `_tag_line_indent()`: the nearest element that starts a line, plus one more
  indent for a tag in the middle of a line after something in its parent that went to a new line (`indentAlreadyUsedBefore()`).
  Attributes that wrap line up with the first (`Alignment`), unless it is on a line of its own.
- **Not the platform's.** `<script>` text is one block moved under its tag (JavaScript and JSON are not formatted: a listed
  difference); `<style>` goes through `CssFormatter` with `inline_start` and `verbatim_comments`; `{{ }}` is one word.
- **Render guard** (`html_render_safe`, on by default): a leaf whose white space would show on the page (`HfLeaf::guard`, from
  `_sensitive()`: inline things, text next to an element in a page where something may leave the flow, a page with `display:
  inline*`, `white-space: pre*`) is made safe, so none is added and none is removed. `html_render_safe = false` is Rider exactly.
- **Options** (`LangFormatOptions`, `.editorconfig` and `--setting`): the tag lists of Rider's HTML page
  (`html_inline_elements`, `html_dont_break_if_inline_content`, `html_keep_whitespaces_inside`, `html_insert_new_line_before`,
  `html_remove_new_line_before`, `html_do_not_indent_children_of`), `html_keep_line_breaks`, `html_keep_line_breaks_in_text`,
  `html_align_attributes`, `html_blank_lines_max`, `continuation_indent_size`, `html_render_safe`.
- **Files.** `lang_format.cpp` keeps the entry point, line ranges, `.editorconfig` and the result map; `lang_format_internal.h` holds
  the writer and the CSS formatter both sides use. Ranges are still the whole file's layout cut to the lines asked for.
- **Test.** `webgpu_tests/html_rider_format/run.sh` formats every `inputs/<group>/<file>` with the group's options
  (`inputs/<group>.args`, recorded with `inputs/<group>.settings`) and requires Rider's recorded output (`record.sh`); the files of
  `inputs/known/` must differ, each with its reason in `known.txt`; every output must format to itself. Unit tests are
  `[HtmlUI][Format][Rider]`.

## Multicol correctness leftovers (task 378)

- **Nested multicol across outer columns.** A multicol container with an auto height, one set of columns (no `column-span: all` child) and no
  `column-height` that sits in another one's flow is cut by the outer columns, as Chrome 159 does: its columns fill what is left of the outer
  column, and the rest carries on in a new row of columns in the next outer column (balanced, the last row; `column-fill: auto` rows are as tall as
  their content). `layout_multicol()` of the outer container decides per run: the run is laid out, `MulticolState::collect_nested()` offers each
  such container as one free interval from where its first column can hold something (`McNested::first_min`, written by the nested container's own
  layout; less room than that moves the container whole to the next column), the columns are filled, and `plan_nested()` turns a cut through it into
  `McPlan` (`LayoutTree::mc_plan[nested]`: owner, the height of the first row = what is left of the outer column under the container's top edge,
  then each outer column's height, and a hash). The run is then laid out again with the cache off (the plan is part of the cache key,
  `LayoutCacheKey::plan` = `FlowCtx::mc_plan_key()`, which is 0 unless the plan's owner is the nearest multicol ancestor) and the nested container
  arranges its columns in those rows (`MulticolState::arrange_in_rows()`, rows stacked without a gap, so the outer cut falls exactly at the end of each
  row: `collect_nested()` gives forced cuts there). Up to 6 passes; a balanced outer container converges on Chrome's answer. An outer container
  starts every layout from no plans (`restart`), so an incremental layout equals one from scratch. `place()` cuts a nested container like any block
  (pieces per outer column; a block already cut by the nested columns maps each of its pieces; `McUndo::RULES`, `FRAG` with piece deltas undo it).
  Column rules of the nested container sit in the row they belong to. Not in a flex/grid/table band (those keep it whole).
- **Widows and orphans** (`mc_line_kind()`): a cut after `c` lines of a paragraph of `n` violates orphans when `c < orphans`, widows when `n - c < widows`
  and `c > orphans` (Blink pulls lines to the next column but never below `orphans`, so a cut after exactly `orphans` lines is the best there is).
  Fixtures `multicol_orphans_matrix` (48 combinations), `multicol_widows_accepted`.
- **Bands are used.** `collect()` had never called `collect_bands()` for flex, grid and table containers; it does now, so the cuts of a table row are
  those every cell allows (a cut between the lines of several cells is held to each cell's orphans: `McIv::srcs`, `McCandidate::more_lines`; side by
  side paragraphs ignore widows, Chrome cuts each on its own). `effective_break()` looks through a band with one item. A forced break inside one of
  several side by side items is still ignored (Chrome fragments each item on its own; one cut for the band cannot say that).
- **Table spacing.** A separated-borders table that ends a set drops the spacing under its last row from its box and from the blocks that end with it
  (`trim_trailing()`, `McUndo::RESIZE`), also with padding or border under the rows; a table that is cut keeps the spacing when it has edges.
  A table with `border-collapse: collapse` has no padding (CSS 2.1 17.6.2: `resolve_edges()` and the intrinsic width).
- **`column-rule-break: none`** carries the rule of a column gap through the gap between rows of columns (`column-height` + `column-wrap`); `normal` and
  `intersection` break it, as Chrome paints them. The last row's rule is as tall as the set. No difference at a spanner in Chrome 159.
- **`grid-lanes-direction: row`** (`GridLayout::run_masonry_rows()`): the lanes are `grid-template-rows`; items are as wide as their content and as tall as
  their lane, dealt out along the rows with the same tolerance rule as columns. `normal` with only `grid-template-rows` given means row. Parity fixtures
  `lanes_row_*` (named `lanes_` so `chrome_dump.mjs` starts Chrome with `--enable-experimental-web-platform-features`).
- **`flow-tolerance`**: `infinite` (stored as `FLOW_TOLERANCE_INFINITE`), a percentage is of the content box in the grid axis (the width for column lanes; the
  spec calls the property `fit-tolerance` now). Chrome 159 has neither name, so unit tests only.
- Not done: `column-span: all` on a box that is not a child of the container (Chrome splits the boxes in between around it); a forced break inside one of
  several side by side items of a band; a cut table with `border-spacing` and borders is a few px off Chrome (fixture left out).

## Performance, round two (task 219)

Measured with `tests/bench_vs_control` (window 960x540, viewport 1920x1080, RTX 4080 under Xvfb, so the GPU rows are read as ratios).

- **Box parameters are read per vertex.** `PAINTER_SHADER` fetches a box op's first five slots (shape, radii, border widths, colour) in `vertex()` and passes them as flat varyings `v_b0..v_b4`; `draw_box()` reads those instead of 80 texels per pixel. Only `kind == 0` rows are read; shadows, gradients and polygons still read their rows in the fragment. The GPU time of every screen drops by about 0.5 ms (main menu 0.98 -> 0.15..0.45 ms). A new box parameter that `draw_box()` needs goes into those five slots or a new varying: a flat varying costs one of the engine's 16 inter-stage variables (14 are used).
- **A canvas group without a material clears only its own rectangle** of the back buffer (`renderer_canvas_render_rd.cpp`; a group with a material, a blur or a mask keeps the full clear, because its shader may sample past the rectangle). It was the cost of every `opacity` group: 30 groups on the inventory took 5 ms of GPU time. Engine change, shared by every `CanvasGroup`.
- **Incremental layout replaces an absolutely positioned child alone** (`FlowCtx::plan_child_rebuild`): a text or style change in a positioned label used to rebuild the whole owner (`body`), so a 5,000 row page laid out again from nothing (330 ms). It now replaces one box (9 ms, the rest answered from the layout cache). Only when the owner is a block container (not flex or grid), every other child of the owner is a plain box of an element, none is an internal form part, and the child stays absolutely positioned; anything else rebuilds the owner as before. `[HtmlUI][Perf][Incremental]` has a document for it, and the random edits compare every result with a full layout.
- **The `env()` variables and the display's accessibility answers are polled once a second** (`HtmlView::env_vars_cache`, `SystemEnv::prefers_reduced_transparency`): rebuilding them cost 0.55-1.3 ms of every update (`sheets and environment` in the bench, now 0.02 ms). The cache is keyed on the view's size, place on screen, scale, keyboard height and `set_env_variable()` calls; `NOTIFICATION_ENTER_TREE` drops it.
- **Input does not force a whole update.** `focus_node()` and `_key_event()` call `_update_if_pending()`, not `update_now()`.
- **Big pages do not paint what is far from the view** (`DisplayListContext::cull_min_boxes`, default 1,500 boxes, 0 = never): `Builder::prepare_cull()` gives every box the rectangle everything inside it paints in (its border box, text and inline pieces, the rectangles of the boxes below) and whether it is "plain" (no transform, filter, mask, clip-path, blend mode, shader, reflection, replaced content, form control or internal part, multicol, border image, text stroke, fixed or sticky position, shadow or outline reaching more than 128 px). `culled(box)` skips a plain box whose rectangle is outside `visible.rect` grown by 256 px, in `walk_blocks`, `walk_inline` and `paint_atomic` (not in `collect()`, which runs before the box's clip and scroll layer are pushed and so sees the wrong `visible`). A layer drawn into a picture of its own (viewport, material, filter, mask) makes `visible` invalid, as a non-translation transform does. Scrolling rebuilds the list for the new window (the painter keeps what it can). 5,000 row list: display list 18 -> 7 ms, canvas items 10 -> 0.2 ms, frame 42 -> 20 ms (Control 35). `[HtmlUI][Perf]` "painting skips plain boxes far from the visible part and nothing visible" compares the culled list with the full one at six scroll positions.

Left (numbers on board task 219): 30 `opacity` canvas groups still cost about 100 us of GPU each (inventory 3.1 ms against Control 0.4); the inventory's text change lays the 500-item grid out again (1.5 ms) because a grid item with overflow visible is not a layout boundary; `prepare_cull()` is 3-4 ms on 20,000 elements and could be kept between updates; memory is about 14 KB per element.

## Theme sheet leftovers (task 381)

**Follow-OS poll (`ThemeDB::_arm_os_poll`, `_poll_os_color_scheme`).** While `gui/theme/follow_os_color_scheme` (or `ThemeDB.follow_os_color_scheme`) is on, the display server's colour scheme is also read once `ThemeDB::os_poll_interval` seconds (default 1) have passed. The poll is a connection to `SceneTree::process_frame` that compares `OS::get_ticks_usec()` with the last read; it is no longer a `SceneTreeTimer`, because a timer counts the scaled step, which is 0 while a game runs at `Engine.time_scale = 0`, and the poll then never fired. `process_frame` is emitted whether or not the tree is paused. The connection is made once for each scene tree (`os_poll_armed` and `_os_poll_tree`), and the first frame after the follow is switched off disconnects it. iOS already has `DisplayServer::is_dark_mode()` and the change callback (`drivers/apple_embedded`, since upstream): nothing was added, only the comment that said otherwise. Only the web display server has no callback and relies on the poll.

**Linked vector components in the inspector (`StylesheetLinkEditor::_decorate_components`).** A component that follows a variable (`position:x`) now reads as the scalar rows do: its `EditorSpinSlider` is read-only and takes the accent colour for its label, the components that follow nothing stay editable, and (when the row has no bottom editor, so the vertical layout of a Vector2) a line under the row lists each linked component as `x: var(--gap)  =  12` (a `StylesheetLinkButton` chip with `info.name` = `position:x`; the chip text starts with the component name). The wide layout of a Vector3 has a bottom editor already, so it gets the read-only slider and the named button but no line. Unlinking rebuilds the row, which drops all of it.

**Not done.** `:not()` guards for incomplete types in `ThemeToStylesheet`: see the task note; the exporter chooses a tier for a whole family and checks it by reading the sheet back, a guard would be a new kind of rule inside that loop and has to be proved against all 799 default theme items; a finer unit than the family (demoting only the failing items to `[item=]`) is the likelier first step. The shutdown timer error did not reproduce.

## HTML Reformat Code: scripts, bindings, doctypes and the render guard per element (task 383)

Adds to "HTML Reformat Code as Rider's HTML formatter does it (task 373)".

- **`<script>` JavaScript and JSON** (`language/lang_format_js.cpp`). The body of a `<script>` with no `type` (or `language="javascript"`),
  `text/javascript`, `application/javascript`, `module`, `text/ecmascript` or `application/ecmascript` is laid out as the IntelliJ
  platform's JavaScript formatter does, and `application/json` and `application/ld+json` as its JSON formatter does. Any other type, and any
  script the reader below cannot read (JSX, decorators, TypeScript, a syntax error, JSON with comments or a trailing comma), is left as
  it was and moved under its tag as a block, as before.
  - `format_script(src, begin, end, json, options, base_level, first_col, measure, ops)` returns a list of `JsOp` (a line break with a
    level, blank lines and spaces of alignment; a space; white space as written; a piece of the source; a piece that holds line
    breaks, written as it is) relative to the level the script's lines start at, or false. `replay_script()` writes them to a
    `FormatWriter`. The layout measures the script with `measure = true` (no margin) when it builds its leaves, to know whether the
    leaf has more than one line, and writes it with the real base level and column.
  - Two steps. A scanner (comments and template literals with their `${ }` are tokens) and a recursive reader that accepts what a
    page writes mark every token with its spacing (`sp`), a forced line break (`lf_min`), whether a source line break stays (`keep`),
    blank lines at least (`blank_min`, or `blank_pre_fn`, which only counts where no comment comes before), and the line its
    indentation hangs from (`ref`, `add`, `vshift`, `align`). A printer then places breaks, indents from the printed lines
    (`line_level` of the `ref` token), writes comments and decides what depends on columns.
  - Rules matched against Rider: statements start lines; braces stay at the end of a line (`else`, `catch`, `finally` follow the `}`;
    `while` after a `do` block keeps its line); a block hangs from the line of its owner (`if`, `function`, the arrow's first token),
    not the line of its brace; a statement body on its own line is one level in; `switch` cases one level in, their statements one
    more; member chains and wrapped expressions hang one level from the start of the statement; wrapped call arguments hang from
    the line of the `(`, and when a later argument is on its own line (or the `)` is) what the first argument holds is indented one
    level more (`vshift`); wrapped function parameters line up under the first; an array and a call are never wrapped by the margin.
  - Object literals: no spaces inside the braces. When the object holds a line break (a property on a line of its own, a function
    body, a line comment) its braces are on lines of their own and its first property too, the other properties stay where they are;
    when the line runs over the margin every property gets a line ("chop down if long"), and when the line is an object inside
    another, the last object that ends in it is chopped and the others only have their braces on lines of their own.
  - Blank lines: kept up to two, one blank line around function and class declarations and class methods (and none added before a
    function whose comment is on the line of the statement before), one after the last `import`. A comment keeps the white space before
    it on its line; a doc comment's lines are lined up under its first, any other multi-line comment is as written.
  - Indentation and tabs follow the options (the continuation of JavaScript is one level, unlike the HTML attribute continuation).
  - JSON puts every member and element on a line of its own, `{}` and `[]` stay, the value follows `": "`.
- **`{{ }}` bindings** are words to Rider and to `_split_text()`: the text splits at white space outside a string (a quote, `'` or
  back tick, inside the braces keeps its white space as written), so spaces collapse to one, a binding wraps at the margin and
  keeps its line breaks like any text, and `(x{{ a }})` is one word (`WORD`s that touch have no space put between them).
- **Doctype** (`_build_doctype()`): its words stand as far apart as written (no space is added or removed), a line break in it stays and is
  indented by the continuation indent, and a line that runs over the margin breaks before the word that does.
- **Render guard per element** (`html_render_safe`): a page that has `display: inline*` somewhere no longer makes the whole page
  safe. `_read_display_rules()` reads the page's `<style>` rules (also inside `@media`, `@supports`, `@layer`, `@container`, `@scope`) and
  `_node_display()` marks the elements a rule or a `style` attribute can reach (the last compound of a selector: tag, classes, id;
  attribute and state conditions are taken as matching) as possibly inline-level (`display: inline*`, `contents`, `table-cell`,
  `table-row`, `flow*`) or a flex or grid container. An element that may be inline is not a block for `_sensitive()`; a
  flex or grid container's children are blocks of their own, so a line break between them shows nothing. Only a script that
  mentions an inline `display`, or rules with rules inside them (CSS nesting) that do, still make the whole page safe.
- **Test.** `webgpu_tests/html_rider_format/run.sh` has the JavaScript, JSON, doctype and `{{ }}` fixtures (`inputs/html/js_*`,
  `json_*`, `t_*`, `html_doctype_*`, `html_script_realistic`, `margin60/js_settings`); the differences that stay are in `known.txt` (other
  script types, comments in JSON, a few statements continued by a parenthesis, white space inside a string of a binding, inline
  elements the page's rules reach). Unit tests: `[HtmlUI][Format][Rider]` "JavaScript", "JSON", "A doctype".

## Editor leftovers: inline style sheets, box model layer in the game, Windows (task 376)

**An inline CssStyleSheet in the UI screen.** `HtmlUIEditor::edit_document()` opens a built-in `CssStyleSheet` (a path with `::`) as a style
sheet named `inline.css` beside its scene (`res://inline.css` for a resource of no scene), the way task 364 opens a built-in
`HtmlDocument` as `inline.html`. `inline_files` maps each made-up path to the resource whose `source` is its text; `_write_file()`
writes to the resource (`_write_inline()`, which also marks the scene unsaved) and `_read_text()` reads from it, so the page menu,
Source view, undo and the Changes tab work as for a file. The sheet is linked from no page, so the preview's own `HtmlView` gets it in
`stylesheets` (`_set_preview_sheets()`; cleared by `clear_document()`), live: the sheet's `changed` re-applies it. The page menu
lists the scene's HtmlViews whose `stylesheets` hold the sheet first (`_inline_sheet_users()`, from `EditorNode::get_edited_scene()`;
an HtmlView with an inline document is offered as `inline-<node name>.html` and writes go to its document), then the project's pages.
The resource changing elsewhere (inspector, undo) updates the Source view. Not covered: the Styles pane lists a page's own rules and
its linked sheets, so an inline sheet's rules appear in the Source view and the preview but not in the Styles pane.

**Box model layer in the game.** The debugger tab's box model diagram sends `html_ui:highlight_layer` `[view_id, layer]` when the pointer
moves over a layer (0 margin, 1 border, 2 padding, 3 content, -1 none). `Inspector::handle_message("highlight_layer")` calls
`HtmlView::set_highlight_layer()` on that view (every other view gets -1); `_tooling_draw()` then draws the selected element's four
layers with the chosen one at alpha 0.9 and the rest at 0.08, as the UI screen's overlay does. `HtmlView::get_highlight_layer()` is
the test accessor (not bound to scripts).

**Windows.** Two defects the stdio language server and the CLI had on Windows, found by cross-compiling the module with mingw
(`scons platform=windows use_mingw=yes target=editor d3d12=no tests=no bin/obj/modules/html_ui`):
- `OS_Windows::get_stdin_buffer()` returned the whole buffer it was asked for, not the `count` bytes `ReadFile` gave, so a pipe that
  delivered a message in two writes read as the message followed by garbage (the other platforms' `fread` waits for all of it). It now
  returns exactly what was read and an empty array at the end of input. `lang_server.cpp`'s `_setmode()` calls do nothing for the
  engine's own I/O (it reads with `ReadFile` and writes with `WriteFile` in `WindowsTerminalLogger`, no CRT text mode) and are harmless.
  The logger turns `\n` into `\r\n` in the header, which is what Content-Length framing wants; a body has no raw newlines (JSON escapes them).
- The module did not compile for Windows: `CONST`, `OPTIONAL`, `near`, `far` and `small` are macros there. Renamed
  (`LangScriptItem::CONSTANT`, `FontDisplay::OPTIONAL_DISPLAY`, locals). Rule: never name an enumerator or a local `CONST`, `OPTIONAL`,
  `IN`, `OUT`, `ERROR`, `near`, `far` or `small`.
Not run: a real Windows machine; the build is a cross-compile of the module's objects only (no link), and tests were not built for it.

## Inspector and a freed edited object (task 389)

Cause: `EditorInspector` keeps the edited object as an `ObjectID`, but its `EditorProperty` children hold a raw `Object *`.
`HtmlUIEditor` held the last `Ref` of a built-in `HtmlDocument` (a resource of no open scene, as the inline source step of
`tests/html_pane_looks` makes). Opening a scene runs `EditorData::clear_editor_states()`, so `HtmlUIEditorPlugin::clear()` released
the document and it was freed while the inspector still showed it. The later `EditorInspector::edit(nullptr)` saw
`ObjectDB::get_instance(id) == nullptr == p_object` and returned early, leaving the property editors; the next refresh
(`EditorProperty::is_cache_valid` -> `Object::get`) read freed memory (signal 11 a frame after the scene opened).

Fix (`editor/inspector/editor_inspector.cpp`, engine file, two small hunks):
- `edit()`: an edited object that is no longer alive (valid id, null lookup) still clears the property editors, even when the
  new object is null; the early return only applies when nothing stale is shown.
- `NOTIFICATION_PROCESS`: if the edited id is valid but the object is gone, call `edit(nullptr)` first.

Predates task 376: it needs only the inline source of task 364 plus a scene opened afterwards (reproduced with the 376 sheet
step removed). It is a latent upstream hazard for any plugin that drops the last reference of an inspected resource.

Test: `tests/html_pane_looks` opens `sheet_scene.tscn` with `EditorInterface.open_scene_from_path` right after the inline source
step and checks the scene is open and the inspector shows no `HtmlDocument`; without the fix the editor dies and the run reports
"did not finish". Proved: reverting the inspector change gives the crash, restoring it 45/45.

## Layout and style performance leftovers (task 379)

- **Viewport change is an incremental layout.** `LayoutEngine::layout_incremental()` no longer refuses a new viewport (`retained_viewport != viewport`).
  With `viewport_changed` it runs step 5 only: the page is laid out again from the initial containing block with `cache_enabled`, and every box
  that is asked what it was asked last time (`LayoutCacheKey`: available space, containing block size, forced size, style) answers from its cache
  and is only translated. The viewport is in the keys of what reads it (the root's space, a percentage height, a fixed box's containing block). `layout_pass()`
  stores `retained_viewport` after an incremental pass. A page in a vertical writing mode (`has_flows`) or with content-visibility boxes
  (`has_skipped`, `has_cv_auto`) is laid out in full as before. A restyle the resize causes (vw units, media queries) marks nodes dirty as ever and
  they are owners of the pass. Measured (`[LayoutPrereq]`, median): game UI 7.6 -> 2.3 ms, 2,000 row list 92-120 -> 2.6 ms.
- **Paragraph cache holds what a big page needs.** `Cache::max_available()` is the larger of 2 MiB of estimated cost and twice the most held since the cache was last
  emptied (`held_peak`, capped at 256 MiB; it was a count of 4096, capped at 262,144, until task 526 made it a size, see below). Before, a page with more than 4,096 paragraphs emptied the whole cache every full layout, so every resize
  shaped all its text again.
- **`paragraph_font_key()` forgets dead fonts.** Over 4096 entries it erases the entries of fonts that are gone (an object id is never reused) and sets the next sweep at twice the size.
  It used to mark every entry invalid and never erase, so after about 4,100 fonts had been made in one process each lookup hashed the font's bytes again: the full `[HtmlUI]` suite ran the
  vertical bench 100x slower (303 ms against 4 ms a layout; the whole suite now takes 7 minutes, it took over an hour). `ParagraphCacheStats::font_keys_computed` counts the hashes.
- **Child list change restyles by what the selectors read.** `StyleEngine` forces every child to restyle after `DIRTY_CHILDREN_CHANGED` only when a selector counts from the
  end (`:nth-last-child`, `:nth-last-of-type`, `:last-of-type`, `:only-of-type`, also inside `:not()`/`:is()`: `Impl::has_structural_from_end`, scopes set it too). The Dom marks every
  sibling of a child put in or taken before the end, and at the end the nearest element before it (`Dom::_mark_last_element_style_dirty()`, which also marks the text and part nodes between), which is all that
  `:first-child`, `:last-child`, `:nth-child()`, `:first-of-type`, `+` and `~` can see. The UA sheet has `summary:first-of-type`, so every page used to pay: an `<li>` appended to a 2,000 row list: style 8.6 -> 0.24 ms (total 27 -> 18 ms), a row appended to the game UI's 100 row list 0.45 -> 0.1 ms.
- **Dev tools.** `HTML_UI_PERF_PROFILE=v1|l5|vbench` (tests/test_html_ui_perf.h, `profile_fn()`) profile a viewport change, an `<li>` append and the vertical bench with the sampling profiler; the binary needs symbols
  (relink the objects without `-s`).
- Not done: collapsed-table scan and `split_groups` still make a layout full (`layout_incremental` bails); hit_ink O(boxes) in `compute_overflow`; ul/ol numbering per-child path; wasm cold layout.

## Accessibility leftovers, round two: the spacing exception, soft wraps, aria-owns and aria-current limits, contenteditable (task 335)

### Audit: WCAG 2.5.8 spacing exception (`view/html_accessibility_audit.cpp`)

`audit_accessibility()` collects one `TargetEntry` per enabled interactive element (`node`, `rect` = its box merged with the
`hit_extent` area and the boxes of the labels that activate it, `exempt` for an inline link inside a sentence), then judges each.
A target under 24 x 24 px passes when a 24 px diameter circle centred on its `rect` (a) comes no nearer than the radius (12 px) to any
other target's rect, of any size, and (b) does not meet the circle of another undersized target (their centres are at least 24 px
apart). Otherwise it is still a `target-size` error, and its message says it can also pass by space. A target that passes on spacing
and is under 44 x 44 still gets the `target-size-comfortable` warning. Inline links in prose are not measured and are not obstacles
either (their bounding box can span several lines). Nested targets (a button inside a link) count as obstacles for each other:
that is what the criterion says. Epsilon is 0.01 px, as for the 24 px test itself.

Changed fixtures: the `target-size` tests in `test_html_ui_accessibility.h` kept their meaning by placing the undersized buttons close
enough together (`#tiny` 2 px above `#mid`; the `.t` buttons of the hit-area test 10 px apart, not 40).

### Soft wraps in a textarea's accessible text (`Accessibility::sync_text`, `A11ySink::create_text_line`)

`AccessibilityServerAccessKit::create_sub_text_edit_elements` appends a `"\n"` text run after every line that is not `p_is_last_line`,
which is right for TextEdit (it treats a soft wrap as a break in its model) but made the text AT-SPI/UIA read longer than the value by
one character per wrap, and shifted every offset after it. `sync_text` now passes `p_last = true` for a line that ends in a soft wrap
as well as for the last line; `p_last` of the sink means "no line break follows this line in the field's text". A hard break is
recognised by `get_text_access()` having dropped its `"\n"` from the line's range, so the next line starts more than one character
after this one's end (`lines[l + 1].start > line.end`); a soft wrap leaves the next line starting exactly at the end. No server API
changed. The caret at a wrap belongs to the line that starts there (`line_of`), as before.
Harness: `tests/accessibility_atspi` has a `Wrapped` textarea (`cols=8`, "alpha beta gamma delta") and check.py asks that its AT-SPI text is the value.

### aria-owns and aria-current: what AccessKit has and lacks

Sources: accesskit-c 0.23.1 (`bin/build_deps/accesskit`), which links accesskit 0.25.1, accesskit_consumer 0.39.1,
accesskit_atspi_common 0.21.0, accesskit_unix 0.24.0, accesskit_macos 0.27.1 (checked in the 0.21.1 / 0.39.2 / 0.27.2 / windows 0.35.2
sources of the same lines in the cargo registry). Nothing was added to the engine for these two, because nothing could reach a
screen reader.

`aria-owns`:
- Done and tested already (task 218): the owner's accessibility children include the owned elements, in the order Chrome uses; this is
  how Chrome's own platform trees show it, since neither AT-SPI nor NSAccessibility nor UIA has an "owns" relation.
- The data model has it: `accesskit_node_set_owns` / `accesskit_node_push_owned` / `Node::owns` (`accesskit.h`), documented to be set
  only for nodes that are not descendants. `AccessibilityServer` has no `update_add_related_owns` (its related setters are controls,
  details, described_by, flow_to, labeled_by, radio_group).
- Missing in AccessKit: `accesskit_consumer::Node` has no `owns()` accessor (it has `controls()`, `labelled_by()`, `active_descendant()`),
  and no platform adapter reads `owns`. AT-SPI's relation set (`accesskit_atspi_common::node::relation_set`) maps `controls`
  to `ControllerFor` and nothing else; `labelled_by`, `described_by`, `details`, `flow_to`, `error_message`, `radio_group` and
  `active_descendant` are not exposed as AT-SPI relations or properties either. accesskit_macos reads `controls` only
  (`accessibilityLinkedUIElements`). accesskit_windows reads `controls` and `aria_current` (UIA `ControllerFor`, `AriaProperties`) and no other relation. So an owned element that is not a DOM descendant can only be shown by moving it into the owner (what is done).
- Needed if AccessKit grows it: a consumer `Node::owns()` and an adapter that reports owned nodes as children of the owner while
  leaving them where they are, plus `AccessibilityServer::update_add_related_owns` calling `accesskit_node_push_owned`.

`aria-current`:
- Windows: done (`AccessibilityServer::update_set_current` -> `accesskit_node_set_aria_current`; accesskit_windows writes it as the UIA
  `AriaProperties` `current=<value>`).
- AT-SPI (Linux): missing. Chrome exposes an object attribute `current:page`; `accesskit_atspi_common::NodeWrapper::attributes()` emits
  only `placeholder-text`, `posinset`, `setsize`, `id` (from `html_id`), `braillelabel` and `brailleroledescription`, with no way to
  pass an arbitrary attribute, and no state for "current". What is missing is a mapping of `Node::aria_current()` to an
  `AccessibleAttributes` entry `current`.
- macOS: missing. accesskit_macos has no `accessibilityARIACurrent`-style attribute; it reads `aria_current` nowhere.
- Not faked: folding "current page" into the description or name would be spoken twice on Windows and is no state anywhere, so it is not done.

### contenteditable (not built): what it would take

Today `contenteditable` gives an element focus and the `textbox` role (`html_accessibility.cpp` role mapping; `HtmlView::_tab_index`),
and nothing else: no caret, selection, typing or text interface. A real one is an editing engine:
1. A selection model over the DOM: anchor and focus as (node, offset) on text nodes, `Selection` and `Range` API, a caret and selection
   rectangle from the layout's text fragments (`Box::text_fragments`, as `FormControls` does for fields), painting of both, and
   movement by character, word, line and block across inline and block boundaries (bidi, soft wraps, collapsed whitespace: a DOM
   offset and a rendered offset differ).
2. Commands: insert text (IME, `insertText`/`insertCompositionText`), delete forward and back across nodes, Enter splitting a block
   (and `<br>`), merging blocks on Backspace, inserting inside inline elements and between them, normalising adjacent text nodes,
   paste of plain and HTML text, cut/copy, and `execCommand` or the `beforeinput` and `input` events with `inputType`, all cancellable.
3. Undo and redo as a stack of DOM mutations that can restore the selection, grouped by typing runs.
4. Interaction with the incremental style and layout (the engine edits by dirtying text and relayouting only what changed).
5. Accessibility, once 1 to 3 exist: `TextAccess` would be built for the editing host by walking its text boxes in order, joining
   blocks with `"\n"`, one line element per laid-out line (the same `create_text_line` path, with `p_last` rules as for textarea); the caret
   and anchor map DOM positions to offsets in that joined text; `signature` hashes it. Rich content (links and images inside) would
   need the text interface to carry offsets of embedded objects, which AccessKit's text model (text runs under one node) does not
   have: such children would be read as plain text.
It is weeks of work with its own test corpus (Chrome's editing behaviour is the reference), so it stays a separate task.

## HTML Reformat Code: leftovers of the Rider match (task 390)

Adds to "HTML Reformat Code: scripts, bindings, doctypes and the render guard per element (task 383)". Each rule below was found by
recording Rider's own output (`webgpu_tests/html_rider_format/record.sh`) for a probe and is held by a fixture there.

- **Blank lines between top-level CSS items** (`CssFormatter::_block`, `_item_class()`). Every item of a sheet is one of four classes:
  - *rule*: a style rule, a declaration, and the at-rules `@scope`, `@property`, `@container`, `@starting-style`, `@view-transition`,
    `@font-palette-values`, `@counter-style`, `@page`, `@media`, `@supports`, `@font-face`, `@keyframes`, `@viewport`, `@layer` and
    `@namespace` once the run below has ended, and `@document` with a block (vendor prefixes such as `-webkit-` are ignored). A
    blank line follows a rule, whatever comes next (a comment too).
  - *plain*: every other at-rule (`@position-try`, `@font-feature-values`, `@foo`, an `@import` after the run, a statement form
    of `@document`). A blank line comes before it after a rule, none after it.
  - *prolog*: the run of `@import`, `@layer` (statement or block) and `@namespace` (until an `@layer` has come) that opens the sheet,
    comments and `@charset` allowed between. None between its items, one blank line before the first thing that is not one of them
    or a comment.
  - *comment*: a blank line before it after a rule, none after it. `@charset` is spaced like a comment.
  The source's own blank lines still count (up to `css_blank_lines_max`). Inside a block: `@scope`, `@document` and `@page` hold their
  rules with no blank line between them; a nested rule after a declaration has one blank line before it, a nested at-rule none; in an
  at-rule with rules (`@media` ...) a blank line follows a rule, not a nested at-rule; `@keyframes` none.
- **Left as a known difference** (`known/css_nested_at_rule_glue.html`): an at-rule block that is the first or a later child of another
  at-rule's body and is followed by a rule, which Rider writes on the line of the `}` with a broken indent, and `@layer b; @layer c {`
  on one line. Also `@import` conditions that Rider's parser trips over (a second `supports()` or `layer()`, upper case `LAYER(`, a dot in
  a layer name, `supports()` and `and (min-width)` together): the engine keeps the line.
- **A declaration with no space after its colon and a `[` after something in its value** (`grid-template-columns:subgrid [x] [y]`,
  `--x:foo [x]`): Rider's parser reads it as the selector of a rule. `CssFormatter::_bracket_declaration()` lays it out as Rider does:
  a blank line before it (not as the first thing of the block), the text with every run of white space one space (a line break
  stays), no space after the colon, a blank line after a `]` that something that is not a word or `[` follows (`1fr`, `!important`,
  the latter one level out) and the `;` on a line of its own one level out (directly after that last piece when there was one).
- **An unclosed `<head>`** ends at the `<body>` start tag (`HtmlSourceTree`'s `_start_closes()`: `head` is closed by `body`). That is the
  tree of the editor and the language service as well, so `<body>` is no longer a child of an unclosed `<head>`.
- **Character width** (`_width_of()`, `_utf16_length()` in `lang_format_html.cpp`). The columns a leaf takes (alignment, the margin) count
  a character of the Hiragana and Katakana blocks (U+3040-30FF), CJK Extension A (U+3400-4DBF), the CJK unified ideographs (U+4E00-9FFF)
  and the compatibility ideographs (U+F900-FAFF) as two; Hangul, kana punctuation, full width forms and emoji are one. A leaf's own
  length (what must still fit) is in UTF-16 units, so a character outside the BMP counts two there and one as a column.
- **`<script>` HTML templates** (`_format_template()`): `text/html` and any type with `template` in it (`text/template`,
  `text/x-template`, `text/ng-template`, `text/x-handlebars-template`, `text/x-underscore-template`, `text/x-vue-template` ...) hold HTML.
  The body is laid out as the children of a `<section>` in a document of its own (the margin less the indent it will have), and its
  lines become `JsOp`s of the script leaf. The first child goes on a line of its own when it is a block as Rider counts them (`div`,
  `li`, `tr`, a component, `button`; not `p`, `h1`, `span`, text), the end tag keeps the source's line break. A body with `<pre>`,
  `<textarea>`, `<listing>`, `<plaintext>` or `<xmp>`, or one that does not read, is left as it was. Other types (`text/x-handlebars`,
  `text/x-tmpl`, `text/plain`, `text/markdown`, `text/ejs` ...) are not HTML.
- **JSON with comments** (`JsPrinter::run_json()`): `//` and `/* */` are read. Inside a value a comment is on a line of its own at the
  level of the member or element after it (before a closer: inside), even when it was written after a comma or a value; one between a key
  and its colon, or a colon and its value, stays where it is (a `//` there is left as it was); a comment before a comma is on its own
  line with the comma glued behind it; one before the closing brace of an empty object puts the brace on a line of its own. Outside every
  value (before the first token, after the last) a comment keeps the line it was on. A blank line after a comment is kept (up to two),
  one before it is not. A trailing comma is still not read (Rider drops it, which changes the text).
- **JavaScript**: a line comment at the first column of a line, inside brackets or between the parts of a statement (before `else`,
  `catch`, `finally`, the `while` of a do), stays at the first column (`JTok::compound`, `FormatWriter::brk_col0()`); a block comment is
  indented as usual. A call whose `(` starts a line is not a continuation line (`a` / `(b)`) unless a `.member` of the same chain
  started a line before. `catch` and `finally` after a comment line up with the `try`. After a comment that had a line break
  before `else`, `catch` ..., the break stays.
- **Script and style indent** (`LangFormatOptions::embedded_indent_size`, default 4, `--setting embedded_indent_size=<n>`, 0 follows the
  HTML's indent). Rider lays out a `<script>` JavaScript and a `<style>` sheet with their own language's indent whatever the HTML's is:
  the body starts four spaces in from its tag (a tag at column 2 has its body at column 6) and each level is four spaces, spaces even
  where HTML indents with tabs. `FormatWriter::fixed_cols` / `fixed_unit` write a break as that many spaces for the span of such a
  leaf; `format_script()` takes `p_base_cols` for the column the lines start at. JSON and HTML templates follow the HTML's indent.
- **Tests**: `webgpu_tests/html_rider_format/run.sh` (190 files: new `css_at_rule_blank_lines`, `css_prolog_runs`, `css_nested_at_rules`,
  `css_bracket_declarations`, `html_cjk_width`, `html_unclosed_head*`, `html_script_template*`, `html_script_json_comments`,
  `html_script_comment_first_column`, `html_script_paren_lines`, `css/at_rules.css`, `css/leading_layers.css`, `css/charset_import.css`,
  `indent2/js_scripts`, `tabs/js_scripts`; known: `css_nested_at_rule_glue`, `html_script_comment_exotic`, `html_script_template_edges`).
  Unit tests: `[HtmlUI][Format][Rider]` "JSON with comments", "A script of type text/template", "JavaScript: a line comment at the first
  column", "A script and a style sheet keep their own indent", "CSS: which at-rules get blank lines", "HTML: an unclosed <head>".

## Canvas group runs and the clip shader's premultiplied picture (tasks 374, 388)

**Canvas group runs** (`servers/rendering/renderer_rd/renderer_canvas_render_rd.cpp`, `_plan_canvas_group_run()`). A plain canvas group (mode TRANSPARENT, no material of its own, no blur mipmaps: what the painter makes of an `opacity` that needs a group) cost a back buffer clear, a children render pass and a switch back to the target, about 100 us of GPU each at Xvfb clocks. In `canvas_render_items()`, when a group begins, the planner scans ahead for further groups of the same kind and plans them as a run: the children of all of them are drawn into the back buffer in one pass (after one clear of the union of their rectangles), then the owners and the items between them are drawn to the target in one pass, in their original order. Rules that keep the pictures identical:
- the groups' rectangles (`global_rect_cache`, grown by one pixel, then compared grown by one more) must not touch; a group whose rectangle touches an earlier one ends the run before it;
- an item that copies or reads the back buffer (`copy_back_buffer`, a material using the screen texture, SDF or time), has a skeleton, a viewport render or is a repeat source ends the run, as does any group with a material, a blur or another mode;
- an owner outside a group, a group left open at the end of the scan, or a run of fewer than two groups is drawn by the old path unchanged.
`GODOT_NO_CANVAS_GROUP_RUNS=1` turns runs off (A/B runs with one binary, bisecting). Measured, Xvfb on the RTX 4080 SUPER, three interleaved rounds, bench_vs_control: transitions GPU 4.36 ms (3.7 to 5.3) -> 0.77 ms, draw calls 183 -> 124, frame 17.3 -> 12.4 ms; inventory GPU 3.39 -> 1.09 ms. Pictures are byte-identical to the old path on seven opacity, clip, filter and backdrop fixtures. `tests/pixel/fixtures/opacity_group_run.html` has a row of separate groups with plain boxes between, groups whose pictures touch, a text-over-fill group and a group in a clipped box; with the neighbour test removed it fails (2.13% off against the 1% limit).

**Filter groups in runs, and hoisting (task 508).** A filter was one canvas group with a material of its own (the filter shader, reading the group's picture as the screen texture), so it never joined a run: Tuckr's 1 px icon outline (four zero-blur `drop-shadow()`s on every inventory icon) was one back buffer clear, one children pass and one switch back per icon, 80% of that UI's GPU time. Now:
- `CanvasPainter::_apply_filter()` tells the engine how far the filter reads past what the group draws (`RenderingServer::canvas_item_set_canvas_group_sample_reach()`, not bound to scripts; `canvas_item_set_canvas_group_mode()` resets it). A filter with no blur and no mip levels reads one tap per drop-shadow subset, so the reach is the largest sum of the shadows' offsets along an axis, plus one pixel for the linear filter; any blur keeps its group to itself (reach negative). The engine's run planner (`_canvas_group_run_rects()`) then lets such a group in whatever its material is: the group has the rectangle of its picture (children and the owner's own rectangle) and the one it reads (that grown by the reach, scaled to global units and by the diagonal when the item is turned), the run clears the union of the second kind, and two groups are apart when each one's reach misses the other's picture (so icons only a few pixels apart still batch; the plain groups' test is the same with reach 0).
- **Hoisting** (`_hoist_canvas_group_run()`): the groups of an inventory bar come icon, count, icon, count, with each count over its icon, so no two neighbours can share a pass. When a group that could join a run lies behind other items that its picture does not meet, those items are moved behind it in the list (the list is rebuilt every frame), so the icons come together and the counts after them, and the planner above finds two runs. The search looks at 192 items from a run's first group at most, 48 left behind, and a budget of 40,000 steps and rectangle tests a frame; a group nested in another, an item that cannot be in a run, or a picture that meets something skipped ends or skips it. Only overlap decides the order of pictures, which is why the moves cannot change one. Only groups of a known reach (these filters) are moved, and a group with a material of its own that may draw anywhere ends the search, because what an item draws outside its rectangle is not known to the engine. `GODOT_NO_CANVAS_GROUP_HOIST=1` keeps runs to groups that already stand together (A/B), `GODOT_NO_CANVAS_GROUP_RUNS=1` turns all runs off; `--verbose` logs "Canvas group runs: N runs of G groups, A groups drawn alone" each frame.
- Measured on Tuckr's café (the jam game at 1944ce7, `bench.gd` of the investigation, the editor binary, RTX 4080 SUPER, Xvfb, 1195x720 in a 200x120 window, vsync off, four interleaved rounds, medians, **PC busy: 1-min load 9 to 14 from other builds**, so the GPU numbers swing, the new ones from 118 to 456 us): café GPU 0.80 ms -> 0.32 ms, draw calls 90 -> 68, main thread 1.92 -> 1.27 ms a frame; cookbook open 1.41 -> 0.56 ms, 207 -> 174 draw calls (runs of 33 and 61 groups: two runs a frame where there were 33 and 61 groups of three passes each). With the runs off the binary matches the old one (0.77 ms, 90 draws). The café's picture is the same byte for byte with and without runs.
- Test: `tests/filter_group_run/run.sh` renders the filter and opacity fixtures with runs, runs next to each other only, and no runs: the three pictures are the same pixel for pixel, and `pixel/fixtures/filter_group_run.html` (outlined icons in rows, packed and touching icons, big offsets, a blur, a rounded clip, text, a rotated icon and an inventory bar of icon and overlapping count pairs) takes 12 group passes against 18 and 51. `MUTATE=1` and `GODOT_NO_CANVAS_GROUP_HOIST=1` prove each check can fail. The fixture also runs against Chrome in the pixel harness (0.38% off).

**Groups drawn elsewhere in the back buffer (task 528).** Hoisting still left two runs where a count overlaps its icon: Tuckr's café took five render passes (the target, the icons' back buffer pass, the target, the counts' pass, the target) against the Control port's one. A run's groups only share the back buffer, and the order of the owners on the target is the order of the list, so two overlapping groups need not take turns: a group that clashes with the ones before it is drawn in a free place of the buffer (`_canvas_group_run_find_shift()`), moved by whole pixels:
- The planner (`_plan_canvas_group_run()`) puts the group just past one of the four sides of a picture it clashes with, keeps the nearest place inside the back buffer that clashes with nothing, and tries again past the picture that blocked a place (at most 24 places). No place, and the run ends before the group as before. The children of a shifted group are drawn that many pixels off (`_render_batch_items()` adds it to their base transform; their clip rectangle moves with them and is cut to the buffer, one scissor per batch, so the children of a run are put in the order of their shift, groups with the same shift together), and the owner reads its picture from there: the shift travels in `InstanceData::lights[0]` (two signed 16 bit pixel offsets, free because no light is drawn), and `SCREEN_UV` in `canvas.glsl` adds it to `gl_FragCoord`, so a filter shader that samples `SCREEN_UV` needs no change, and nor does a child that does. A canvas with a light (or a directional light) never shifts a group.
- Hoisting runs first when groups were shifted (`_hoist_canvas_group_run()` with no planned count): the icons then draw as one batch and the counts as the next, instead of one batch each by the filters alternating.
- `GODOT_NO_CANVAS_GROUP_SHIFT=1` keeps every group where it stands (read every frame, so a probe can switch it between phases for an in-process A/B); `--verbose` adds "N groups drawn elsewhere in the back buffer" to the runs log. What a custom material on a child draws by `FRAGCOORD` (not `SCREEN_UV`) is not compensated; the HTML UI has none.
- Measured on Tuckr's café (33 groups in the bar, a 200x120 window of a 1200x720 target, RTX 4080 SUPER under Xvfb, one process with the shift switched every phase of a second, 30 interleaved pairs, twice): render passes of the canvas 5 -> 3, draw calls 38 -> 39, GPU time 457 -> 421 us and 124 -> 104 us (the card clock moved between the two runs; paired ratios 0.93 and 0.88, shifted faster in 29 and 26 of 30 pairs). The picture is the same byte for byte with and without the shift, in the café and in every fixture.
- Test: `tests/filter_group_run/run.sh` now renders four ways (all, no shifts, no hoisting or shifts, no runs). `pixel/fixtures/filter_shift.html` (icon and count pairs at the top and the bottom edge of the page, in a box that clips, turned and scaled, overlapping opacity groups, big outlined boxes with nowhere to go) takes 2 runs against 4 and 25 and has the same picture each way; the filtered icons' fixture takes 3 passes against 12. `GODOT_NO_CANVAS_GROUP_SHIFT=1 run.sh` proves the pass check can fail, and leaving out the children's move, their clip's move or the shader's `SCREEN_UV` offset each fail the picture check.

**Clip shader and a group's premultiplied picture.** The rounded and polygon clip shader reads the group's picture as premultiplied (`mask_shader_code()`): where the children paint nothing the clip stays transparent, so the card edge of an outline filter over a rounded `overflow: hidden` box has no dark fringe. `shader_css/golden/filter_rounded_clip.png` was redrawn for it (0.43% of its pixels; the older picture had brown pixels on the corner arc).

Not done (task 388): runtime atlasing of small images and asynchronous image decode. A probe (500 slots with `<img>` icons from 100 files against one sprite sheet) gave update 4.8 -> 3.6..4.1 ms and render CPU 0.7 -> 0.35 ms for the sheet, the same draw calls (1,502) and GPU time, so atlasing would save about a millisecond of CPU a frame at 500 distinct images and nothing on the GPU; it needs every consumer of `html_ui_load_image()` that wants a whole texture (shader samplers, mask packing, border-image slices) to keep the real texture, edge padding, and one upload of a dirty atlas per update. Decoding off the main thread needs a pending state that is neither "broken" (alt fallback) nor sized, and a relayout when the picture arrives.

## Drags through HtmlView3D panels, the panel gizmo and device checks (tasks 252, 237)

**Routing.** A panel's page lives in its own SubViewport, so Godot's drag state (`gui.dragging`, per Viewport) of a drag that left
the page is invisible to other panels' SubViewports and to the Controls of the viewport the panels are in. `HtmlView3D` is the
coordinator (`view/html_view_3d_drag.cpp`). While one of its pointers (`Pointer::buttons` has LEFT) carries an HTML drag
(`DragDrop::is_pointer_drag()`: active, not foreign, `KIND_MOUSE`) and the ray is off the panel's own surface (`Pointer::on_surface`
false), `_drag_update()` (called at the end of `_pointer_move`, and every frame by `_drag_tick()` from the node's internal process)
routes the drag, in this order:

1. `DragDrop::hand_over()` (the page's `_to_native`: dragleave, then the page's own Viewport carries it), so a custom mesh, where
   the pointer never goes beyond the page rectangle, works too.
2. A **Control** of `get_viewport()`: the ray's point at `DragRoute::distance` (where it meets this panel's own plane or cylinder)
   goes through the panel's Camera3D (`unproject_position`), `Viewport::gui_find_control()` finds the Control under that screen
   position and `can_drop_data()` is asked from it up its parents (a MOUSE_FILTER_STOP ends the climb, as `Viewport::_gui_drop`
   does). The viewport carries the drag too from an anchor Control (`force_drag`), so its Controls see DRAG_BEGIN and DRAG_END and
   the drop is `gui_perform_drop_at()`. A Control that accepts wins over a panel (the 2D UI is drawn over the world).
3. Else the nearest other visible panel with `mouse_input` under the ray (`_pointer_hit`): its page gets the drag as a foreign one
   (`DragDrop::route_over()` = `can_drop()` plus `routed = true`): dragenter, dragover with the very `HtmlDataTransfer` the source
   made. A routed foreign session is not ended by where Godot's mouse is (the SubViewport has none); the router ends it
   (`route_leave()`: dragleave and reset, or `route_drop()`: drop and reset).

The release (`_pointer_button`, before it reaches the page) is `_drag_release()`: a page that accepts gets `drop`, a Control gets
`gui_perform_drop_at`, and the source's `DragDrop::set_external_result(1 or 0)` makes its Viewport DRAG_END (which the release
causes in its own SubViewport) end as accepted or refused, so `dragend.dropEffect` is the operation the target chose. A drag that
ends by itself (Escape, a pad's B, `cancel_drag()`, the panel hidden or removed) is noticed by `_drag_tick()`/`pointer_exit()`/
EXIT_TREE and `_drag_abort()` gives the page and the Control their leave and cancel. The ray coming back onto the panel's own
surface leaves the other targets and hands the drag back to the page.

**Ghost.** The page's own ghost (a top-level Control in the SubViewport) is hidden while routed. A copy of it
(`DragDrop::make_ghost_copy()`, replays the same display list into a `GhostCopy`) is drawn by a second SubViewport (transparent,
one frame) on a QuadMesh with an unshaded, alpha, depth-test-free material at render priority max, in a top-level Node3D child of the
panel. `_drag_place_ghost()` puts it where the ray points: on the page it is over (turned as that page is), else at the ray's
plane distance turned to the camera, with the point the pointer holds on the ray. Page pixels become metres by the source panel's
`size / resolution`. `get_drag_route(pointer_id)` returns the state (`target_panel`, `target_control`, `ghost`, `ghost_quad`,
`screen`) for scripts and tests. Not routed: touch and keyboard/gamepad drags (they have no ray).

**While a panel holds the pointer.** `_held_elsewhere(id)`: a panel whose pointer `id` has no button does nothing for it (no hover, does not take the event) while another panel's same pointer holds one, because the real mouse is one pointer for every panel, and `HtmlView3D::input()` of whichever panel comes first in the tree would otherwise take the motion of a drag that is over it. A panel that leaves the tree mid-drag (`NOTIFICATION_EXIT_TREE`) lets go through `_drag_abort(id, true)`: its ghost and the viewport anchor are freed with `queue_free()`, since a parent that is removing children cannot take them away (a crash found by mutating the tests).

**Pad drags** (`DragDrop::nav_input`): B (JoyButton B) cancels a carried drag (`ui_cancel` has no pad button in Godot's default
map); a D-pad direction or stick tilt held while a keyboard or gamepad drag is carried repeats after `html_ui/drag/gamepad_repeat_delay`
(400 ms) every `html_ui/drag/gamepad_repeat_interval` (180 ms), until it is let go (`_pad_repeat`; keys keep using their own echoes).

**Held pad directions** (`HtmlView::_handle_nav_action`, `_nav_step`, `_nav_repeat_tick`; task 607): a D-pad button or stick tilt that presses
`ui_up/down/left/right` steps once (`nav_held` has a bit per direction: the stream of motion events a held stick sends is swallowed
until an event releases that action), then repeats `_nav_step` with the first event after `html_ui/input/gamepad_repeat_delay` (400 ms)
every `html_ui/input/gamepad_repeat_interval` (140 ms); `_nav_release` lets go on an event that releases the action, and the per-frame tick
asks `Input::is_action_pressed` as well (focus lost, no release event). Keys keep their own echoes. A focused range (the directions along its
track) or closed drop-down select (left and right) takes the step as the matching key through `FormControls::pad_step` before the focus
moves; up and down on a horizontal range, a list box and everything else still move the focus.

**Custom meshes.** A held pointer that leaves a `SHAPE_CUSTOM` surface carries on in the plane of the last triangle it was over
(`Pointer::last_tri`, `_raycast_local(..., p_tri_hint)`), the triangle's UV mapping continued linearly, so the page position keeps
moving instead of freezing at the edge.

**HDR.** The Controls in an HtmlView's slots (`slot_controls`, set by `_position_slots`) are scaled by the paper white multiplier
through their canvas item's own modulate (`_hdr_scale_slots`), the script's `modulate` property left alone; `get_slot_brightness()`
says what a Control is scaled by.

**Editor gizmo.** `editor/html_view_3d_gizmo_geometry.*` (pure) and `editor/html_view_3d_gizmo_plugin.*` draw an HtmlView3D's
outline (rectangle, arc, or the custom mesh's box), the arrow of the side pointers hit (both when double sided) and the pointer
reach, with handles for width, height, corner (a quad only, keeps the shape) and `max_pointer_distance` (0 is unlimited, shown at
1.5 m); undo through `EditorUndoRedoManager`. Registered by `HtmlUIEditorPlugin`.

**Device-check kit.** `tests/html_ui_device_checks/` (README there): the page of the hand-off cards' checks; results in
`user://device_checks.json` and `DEVICE_CHECK {json}` console lines; `run.sh` drives its own pad, mouse and pinch paths under Xvfb
(`SELFCHECK` lines).

**Mip chain cost (task 237, measured 2026-12-13, RTX 4080 Super, Xvfb quarter-size window with full-size render, scons builds of other
trees running at the time so absolute numbers are noisy; `pkgO/bench`).** N panels animating every frame (`REDRAW_ALWAYS`), 3 interleaved
runs per row, medians, wall ms per frame with the mipmapped copy minus without: 4 panels at 1024x576 +0.74 (0.18 per panel), 16 at
1024x576 +5.2 (0.32), 4 at 2048x1152 +1.1 (0.27), 16 at 2048x1152 +6.1 (0.38). Four times the pixels moved the per-panel cost by
about 20 %, so it is mostly a fixed per-redraw cost, and the main thread's process time doubles (16.2 against 8.3 ms for 16 panels) while the
GPU timestamps of the main viewport move by 0.03 ms and the panels' own by 0.3 ms: it is mainly the CPU side of recording the blit and
`generate_mipmaps` (`DrawableTexture2D`) for every redrawn panel, not the GPU's work, which the viewport timestamps do not cover
(the copy runs in a frame-drawn callback). An idle panel (`REDRAW_ON_CHANGE`) costs nothing. Rule of thumb: about 0.3 ms of main thread
per animating panel per frame; for a wall of always-redrawing panels turn `mipmaps` off or lower `max_redraw_rate`.

## Asynchronous image decode and runtime atlasing (task 393)

**Decode scope** (`paint/image_decode.{h,cpp}`). `html_ui_load_image()` is synchronous unless an `ImageDecodeScope(true)` is open on the main thread; `HtmlView::_update()` opens one for every update that is not forced (`async_image_decode && !p_force`), so a frame never decodes a picture in place while `update_now()` (a forced update) still does. In the scope a picture that is not cached becomes a decode job and the call answers `IMAGE_PENDING` (`html_ui_load_image(url, base, gate, &state)`; `ImageState` is `IMAGE_READY`, `IMAGE_PENDING` or `IMAGE_FAILED`) with a null texture. The gate's checks (path, count, header size) still run first and synchronously; a file that is neither a resource nor on disk is `IMAGE_FAILED` at once, with nothing to wait for.

**Jobs.** `ImageDecode::start_file()` / `start_data()`: a `ResourceLoader` threaded request when the path is an imported resource, else a `WorkerThreadPool` task that reads and decodes into an `Image` (a data: URL's bytes likewise), else, with no threads (`!THREADS_ENABLED`, or no pool threads, or one processor: a web export without thread support), a job `tick()` decodes in place, except that on the web (`WEB_ENABLED`) a png, jpeg or webp file that is not an imported resource, a data: URL of those types, or the PNG or WebP streams of an imported 2D texture whose `.ctex` is lossless or lossy compressed (task 741: `ImageDecode::ctex_browser_plan()` reads the 36 byte file header and 16 byte stream header and accepts L8, LA8, RGB8 and RGBA8 only, each stream passing `browser_matches_engine()`, one browser job for the picture and all its mipmap levels (the worker reads them back together, one graphics-process round trip, as one image with mipmaps); `ctex_finish()` converts that to the header format as `CompressedTexture2D::load_image_from_file()` does to each stream, which is all the engine does after decoding, the importer having baked in everything else; not for a texture already in `ResourceCache`, nor VRAM compressed, Basis Universal or uncompressed ones; the result goes to the store as an `Image`, so it is a texture of the page's own, or an atlas region), is handed to the browser (task 740: `godot_js_html_ui_image_decode_*` in `library_godot_html_ui.js`: a worker runs `createImageBitmap` with `premultiplyAlpha: none`, `colorSpaceConversion: none` and `imageOrientation: none`, uploads the bitmap to a WebGL 2 texture unpremultiplied and reads it back, so the RGBA pixels equal the engine decoders'; `Job::web_id`, `ready()` polls, `complete()` takes the pixels or, when the browser failed or a synchronous request cannot wait, cancels and decodes in place; project setting `html_ui/images/web_decode`, on; `Module['htmlUiImageStats']` counts started, ready, failed and cancelled for the web test). `ImageDecode::tick(budget_usec = 2000)` (each view calls it every frame) takes finished jobs in the order they were requested, makes their textures (or places them in the atlas) on the main thread, stops for the frame when the budget is spent (one job is always taken), and uploads the dirty atlas pages once. The result goes into the image cache; a failed decode is cached as null, as the synchronous path does. `wait_for(key)` / `wait_all()` finish jobs now (hold and delay do not apply), and a synchronous request for a key whose job is running waits for it. `html_ui_clear_image_cache()` waits for the tasks and drops every job. `set_hold(true)` keeps finished jobs from `tick()` (tests); the project setting `html_ui/debug/image_load_delay` (seconds) keeps each picture pending at least that long (looks, slow-disk simulation).

**Arrival.** Every arrival is appended to a log (`ImageDecode::serial()`, `arrivals_since()`, 4,096 entries; a reader that fell behind treats everything it waits for as arrived). A view collects the keys it found pending during its updates (`image_waits`); `HtmlView::_images_poll()` (each `_frame`, and `update_now()` with a wait) takes the arrivals that are its own and `_images_arrived()` (`view/html_view_images.cpp`) marks only the elements that use them: an `<img>`, `input type=image` or `<video poster>` by its attribute, and any element or pseudo-element style by `generated_image_url`, `list-style-image` and `content: url()` (layout and paint), `background-image`, `mask-image`, `mask-border-source` and `border-image-source` (paint only). The images are one job per key however many views and elements want it.

**Pending state in layout and paint.** A pending `<img>` or image input has the intrinsic size 0x0, so it takes its `width` and `height` attributes or its CSS size, else nothing (as a browser's does); it is not broken: no alt text, no 16x16 icon (`img_is_broken()` is false, the painter's broken icon is skipped). A `content: url()` image that is pending makes no box and a pending background paints nothing; both appear when the picture arrives. SVG, Lottie and the `<video>` poster paths are unchanged (an SVG is still read in place).

**Settings.** `HtmlView.async_image_decode` (default: project setting `html_ui/images/async_decode`, on, and off when the editor hint is set); `HtmlView.get_pending_image_count()` is C++ only (tests).

**Atlas** (`paint/image_atlas.{h,cpp}`, off by default: `html_ui/images/atlas`, `GODOT_HTML_UI_ATLAS=0|1` overrides it for A/B runs). A decoded picture of at most 64x64 px that arrives through the decoder is copied, with its edge pixels repeated one pixel around it, into a 512x512 RGBA8 page (shelf packing; the page's CPU copy is kept for the next update and for `make_whole()`), and the cache holds an `AtlasTexture` of its region. `html_ui_load_image(..., p_atlas_ok)`: only the `<img>` layout and paint sites pass true; every other caller (shader samplers, masks, border images, backgrounds, list markers) gets a texture of the picture alone, made from the page on the first such request and cached. Pages upload once per `tick()` (`ImageAtlas::upload_count()`). Pictures from the resource loader, bigger ones, and every synchronous decode keep textures of their own.

**Atlas decision (measured on 2026-12, left off until task 715 turned it on: see below).** `bench_vs_control`'s 500 slot inventory with `<img>` icons (100 files, 36x36), `GODOT_HTML_UI_ATLAS=0|1` interleaved, 5 rounds, RTX 4080 SUPER under Xvfb: main thread work before draw 3.18 -> 3.04 ms (the off runs span 2.94 to 3.39), render CPU 0.60 -> 0.58 ms, GPU 3.34 ms both, draw calls 1,531 both, canvas items 1,062 both, frame 17.3 -> 17.1 ms. The 500 `<img>` draws stay 500 draw calls whatever texture they read; the 1 ms the earlier sprite sheet probe saved came from one CSS background instead of 500 elements, which atlasing cannot give. So `html_ui/images/atlas` stayed off. That measurement was of 500 `<img>` draws that each followed another texture in the run; once a run's ops are drawn grouped by texture (`_plan_run()`, task 715: see "GPU side of painting" below) the icons of a run that share a page are one batch. On the list of `tests/gpu_paint` the atlas alone moved no draw call (the ordering took 255 to 120), so it is on for the fewer textures and uploads, not for a count of draws. Imported (resource loader) pictures are copied in only when `Texture2D::get_image()` returns them uncompressed and at most 64 px. Tests: `[ImageDecode][Atlas]` (one upload for forty pictures, padding ring, region callers only, off means own texture).

**Decode numbers.** 16 PNG files of 1024x1024 in one page, first frame 331 ms decoding in place, 137 ms with `async_image_decode`; arrival frames 12-13 ms (a 2 ms budget of texture making a frame) against 9.6 ms idle. 500 small imported icons: 155 -> 147 ms (the first frame is mostly the engine's own start).

**Tests** (`tests/test_html_ui_image_decode.h`, `[HtmlUI][ImageDecode]`, 20 cases): pending size and not broken, attribute size kept, arrival relayout, background paint-only arrival, broken on arrival (icon and alt), missing file broken at once, file decode, image removed before decode ends, view freed with pictures pending, 120 images at once, `wait_all`, `update_now()` synchronous, async off, two views on one picture, inline slices (no threads), atlas (4 cases + off).

## Vertical form controls, ruby against em boxes, emphasis shapes, upright glyph origin (tasks 380, 386)

**Controls that run down the page.** The UA rule that forced `horizontal-tb` on `progress`, `meter`, `input[type=range]` and `input[type=color]` is gone, and the
sheet is written in logical terms for them and for what they hold: `inline-size`/`block-size`, `margin-block`/`margin-inline`, `padding-block`/`padding-inline`
(progress and meter 10em x 1em and 5em x 1em in their own axes, the slider 129 x 16, the swatch 50 x 27, a list box row `padding-block: 0 1px; padding-inline: 2px`).
The bar parts of progress and meter centre themselves across the control with the physical offsets a vertical control needs
(`:-godot-vertical`, `:-godot-vertical-lr`). `_sync_progress()` and `_sync_meter()` write the value part's `inline-size`, not `width`. Chrome 159 sizes them that way (a
vertical bar is 16 x 160, the slider 16 x 129, the swatch 27 x 50) and draws them turned. The slider runs down the page from its start; `range_runs_down()` says which way
(down in vertical-rl and vertical-lr, up in sideways-lr and in a right-to-left vertical one). `FormControls::_set_range_from_point()` reads the pointer along the track's axis,
and `_range_key()` follows Chrome: in a vertical slider Down adds when the track runs down and Up when it runs up, Right adds and Left subtracts (the other way round in
sideways-lr), whatever the direction; a horizontal slider is as before. The number field's spin buttons and the search field's clear button are not drawn in a vertical field
(Chrome hides them, hovered or not).

**Date and time fields** in a vertical page: the area's own padding is physical (`1px 0`, as Chrome's wrapper), the field row is a flex row along the line, and
`datetime_edit_slack()` (layout/box_tree.cpp) puts the room the shown values leave after the last field on the side the line ends at (bottom, top in sideways-lr or a
right-to-left line) and takes the area's own padding along the line out of it. Not done: `datetime-local` with AM/PM is 0.8 px short of Chrome (the horizontal
leftover of task 386).

**Select picker beside a vertical select.** `FormControls::place_popup()` opens the picker of a `<select>` whose box runs down the page on the side its blocks
stack towards (the left of a vertical-rl select, the right of vertical-lr and sideways-lr), when its blocks fit there or there is no more room on the other side; it starts where
the line starts (the top; the bottom in sideways-lr or a right-to-left line) and is as long as the select at least (`min-height`, `max-width` the room). The base select's
arrow (`::picker-icon::before`) points at the block end (left in vertical-rl, right in vertical-lr), centred along the line and half a line from the block start, and its
`min-*`/`padding` are logical. Not done: the checkmark of the chosen option is drawn unturned; a classic `<select>`'s picker follows the writing mode of the select (Chrome's
native menu is horizontal; the headless browser cannot show it).

**CJK in fields stands upright.** A text field, textarea, button or select with `writing-mode: vertical-rl|vertical-lr` and `text-orientation` other than `sideways`
marks its fragments `central` with `orientation` = the style's, puts `baseline` on the central baseline and `alpha_baseline` where the sideways glyphs were, and
stores the shown string in `Box::text` (the paint reads characters from it), exactly as the layout's own vertical text does (`FormControls::_build_text()`).
Not done: Latin letters in `text-orientation: upright` are measured with their horizontal advance (a textarea wraps later than Chrome's), and the `vert` forms of
brackets and the long vowel mark are the horizontal glyphs.

**Atomic inlines wrap by their parent's `white-space`** (layout/inline_layout.cpp): the flags of an atomic's character come from the parent's style, not its own. A time or date
field is `white-space: pre`, which made two of them share a line that was too short, in any writing mode.

**Ruby against the em boxes.** Blink places an annotation by the em boxes of its line and the base's (`ruby_utils.cc` `ComputeEmHeight()`, `RubyBlockPositionCalculator`):
over the base, the annotation's baseline is `base_em_ascent + annotation_em_descent` above the base's baseline, under it `base_em_descent + annotation_em_ascent` below,
and the line grows by the annotation's em box, not its line box. An em box is the union over the faces a line was shaped with of the OS/2 typographic ascender and
descender, scaled to sum to the font size (hhea without a typographic ascender), each rounded up to whole pixels and never beyond the primary font's rounded ascent and
descent; at the central baseline (upright vertical text) it is the em box split in half. `ruby_em_extent()` (layout/ruby_layout.cpp) computes it from the glyph runs'
face RIDs, `font_em_split()` (layout/font_resolver.cpp) finds a face's ascender share (`FontVerticalMetrics::typo_ascender`/`typo_descender`; the face behind a RID
is remembered when a font chain is resolved, `note_font_chain()`, because shaped text is shared between views and names faces of chains the style no longer resolves to).
Ruby fixtures `ruby_basic`, `ruby_lines`, `ruby_overhang`, `ruby_rb_rtc`, `vert_ruby`, `vert_ruby_sideways` hold the Chrome 159 numbers with no tolerance.
**Annotations of a line are at one level** (task 394). Blink puts the annotations on each side of a line at one distance from the baseline: the tallest base em box and the deepest
annotation em box among the columns of the line, so a Latin base beside a Japanese one, or a Latin annotation beside a kana one, move each other's annotations (the same line is 1 px taller
than either column alone). `layout_ruby_column()` lays a column out at its own level and keeps what it needs in `Box::ruby_em_base`, `ruby_em_ann` and `ruby_ann_reach`; the line pass in
`inline_layout.cpp` takes the maxima over its columns, and `FlowCtx::layout_ruby_level()` puts base and annotation at that gap again (idempotent, from the stored values, so a column laid out
on another line is put back) and returns how much taller the column got; the line's top and bottom, the placement of the box and `aligned` boxes use it. Fixture `ruby_line_level` (every
combination of Latin and Japanese base and annotation, alone and mixed, under, wrapped lines) and `ruby_mixed_line`, now at 0.5 px.
**An annotation reaches into the line above only as far as that line has room** (task 394; `inline_layout_algorithm.cc` `SetAnnotationOverflow()`, `ruby_utils.cc` `ComputeAnnotationOverflow()`).
Blink does not count an annotation in the height of its line. From the line's content (the text's and the bases' em boxes, the annotations' far edges) and its line box it takes how far
the content overflows the line box at its start and end and how much room it leaves there. The overflow at the start borrows the room the previous line leaves at its end and moves
the line down by the rest (the first line borrows the block's padding and border); the overflow at the end makes its line taller, and a next line with room at its start moves up into
it by the smaller of the two. The last line grows by what its padding and border do not hold. `FlowCtx::layout_inline()` keeps the previous line's room and overflow (`ann_prev_space`,
`ann_prev_overflow`) and works it out for a paragraph with ruby columns only (`ann_any`); the text's em extents come from `ruby_run_em()`, the columns' from
`Box::ruby_base_up/down` and `ruby_ann_ext`. A top or bottom aligned box meets the line box proper, inside what the overflow added (`ann_grow_top`, `ann_grow_bottom`). Fixtures
`ruby_spare_over` and `ruby_spare_under` (line heights 18 to 28, Latin and Japanese bases and annotations, text after the columns) and `ruby_spare_mixed` (padding, a taller span, sub and
sup, `vertical-align: top`, a small font, vertical-rl and vertical-lr, annotations under). Not done: the room a previous block leaves does not reach the next block's first line (Blink
passes it from block to block); a line's text emphasis marks are not part of its content.

**Emphasis marks.** Sesame is the silhouette of Noto Sans CJK's tadpole (U+FE45 filled, U+FE46 outlined; 32 points, in ems of the text), double-circle a ring of 0.175 em with a
0.12 em dot or a 0.07 em inner ring, 0.03 em strokes (measured from Chrome's glyphs, pixel fixture `emphasis_marks_glyphs`); a sesame mark sits like the other large marks.

**Upright glyphs.** A glyph from another face than the line's own (the Japanese fallback of Latin text) stands on its own face's central baseline, which is
`(rounded ascent - rounded descent) / 2` of that face; Chrome sets it that far (less the same of the line's primary font) to the right of the line's central baseline,
in vertical-rl and vertical-lr. `CanvasPainter::_draw_vertical_text()` adds `face_shift`; the ink of a 60 px Japanese glyph was 4 to 5 px too far left (about 2 px at 20 px).
Pixel fixture `vert_upright_big`; the vertical pixel fixtures' mean tolerances came down (`vert_text` 1.6, `vert_ruby` 1.5, `vert_decor` 3).

## Horizontal text and form leftovers (tasks 386, 380)

**A space after an atomic inline.** `layout/inline_layout.cpp`: the break opportunity after an atomic inline is not set when a space or tab follows it
(UAX 14 LB7), so a collapsible space after an atomic wider than its line hangs at the end of that line instead of starting the next. Fixture
`inline_space_after_overflow_atomic`. A pre-wrap space that hangs after an atomic is a text rectangle of its own, as Chrome reports it (a piece with no characters on the line but its tail, `Piece::tail_only`); preserved
spaces that end their text node belong to its rectangle wherever the line breaks after them (`Lead ` in its own span is one rectangle); `white-space: break-spaces` may break between an atomic and the space
after it, and only the first line's leading spaces are rectangles of their own there (task 394).

**Ellipsis on left-to-right lines with bidi text, and clamped lines.** A left-to-right line with right-to-left runs is cut *after* `reorder_pieces`, at the
right of what is on screen: a left-to-right run keeps the start of its text, a right-to-left one the end (its visual left). Pieces past the cut are kept
as `Piece::hidden` at their natural places, as on lines without bidi (`keep_hidden` is now always true: a `-webkit-line-clamp` cut keeps them too).
`cut_logical()` runs first only when the paragraph has no bidi, or when `reorder_pieces` found nothing to reorder. A box still open at the end of an
ellipsized (clamped) line gets a fragment reaching `natural_x`, the end of the cut text, not the ellipsis. Fixtures: parity `inline_ellipsis_hidden_clamp`,
pixel `text_overflow_bidi_ltr_ellipsis`. The "RTL ellipsis glyph spacing" item was already fixed by 036fab9 (the space between two words of one direction).

**List box overflow.** `select[multiple]` and `select[size>1]` carry Chrome's `overflow: hidden scroll` in the UA sheet, so the cascade lets an author
`overflow` replace it per axis; `select::-godot-select-list` is `overflow: inherit`, and `build_element_box_inner()` lays the select's own box out as
`overflow: visible` (a copy in `tree.anonymous_styles`). Fixture `sb_form_listbox_overflow`.

**Focused selection.** In a focused field the selection is #3367d1 with white text (#0b3fa9 when `scheme_dark`); an author `::selection` replaces both
(no background when it gives none, the field's own text colour when it gives no colour). Pixel harness: `godot-state` kind `selectall:#id`.
Fixtures `form_text_selection*`, `form_dark_text_selection`.

**Date placeholders.** `date_placeholder()` (`view/form_pickers.cpp`): dd, mm, yyyy and the week prefix in the language of the OS locale
(`DATE_PLACEHOLDERS`, Chrome 159's words for 36 languages; left out: right-to-left languages and patterns with more than a prefix, which keep the English words),
then `TranslationServer::translate(word, "HtmlUI date field")`, so a project translates `dd`, `mm`, `yyyy`, `Week ` with that context. Not done: the other
pieces of those patterns (Chrome's ja/zh/ko/hu/bg field order, trailing marks and week/month patterns). Test: `placeholders of a date and week field`.

**Time fields.** An empty AM/PM field shows `--` (Chrome: `--:-- --`); a week or month input's year shows `----` and the month name nine dashes. The
room for AM and PM was the field's own text ("AM"), which made time fields in proportional faces 0.6 to 1.7 px narrower than Chrome's; they now match.
Fixture `form_datetime_time_fonts` (Parity and Arial rows), pixel `form_time_empty`. `datetime-local` in proportional faces is still 0.5 to 1.8 px narrower
(the laid-out text is a little off the linear widths the room is measured with; measuring `shown` at the whole-pixel size made it worse). The picker indicators
are opaque (Chrome's are, black), their shapes (calendar tabs, a clock hand pointing at four) are not matched.

**Popup colours.** The date picker (`::-godot-picker` and the calendar) takes Chrome's: border #bfbfbf, radius 2px, no shadow, black weekday letters, outside days #767676,
Clear and Today #0078d4. Not done: its layout (Chrome's is more compact, with a month drop-down and up/down arrows), the select popup (Chrome's follows the system theme),
hover and focus colours. `tests/pixel/look_date_open.gd` captures ours.

## Date and time fields, the calendar popup, forms in vertical text (task 391)

**Edit area width.** `datetime_edit_extent()` (layout/box_tree.cpp) is the width Blink gives a date or time field's edit area: the sum over its fields of the widest value each can hold
(`data-godot-widest`) plus the field's padding, rounded up to a whole pixel, less the area's own padding along the line. The area takes it as `min-width` (`min-height` in a vertical
frame) on its style copy, not as padding added to the shown values' width, so a pair kerned across two fields no longer shortens the area. The fields and separators of an area are
`display: inline-block` (`margin-block: -1px` on the fields keeps the line box the inline padding gave), each its own paragraph, as Chrome's flex items are: text is not kerned across
two of them. Fixture `form_datetime_local_fonts` (Parity and Arial rows).

**Calendar popup** (`FormControls::_rebuild_picker()`, the `::-godot-calendar-*` rules of ua_stylesheet.css) is laid out as Chrome's calendar_picker.css (Chrome 159's own resource,
read from its resources.pak): the picker has 10 px of padding and a 1 px border, so 218 px wide with 7 columns of 28 px; the header has the month and year as a drop-down at the left
(`-godot-pe-calendar-title`, action `months`, short month name as Chrome does when "September 275760" would not fit, a CSS triangle `-godot-pe-calendar-disclosure`) and the up and down arrows
(`calendar-prev`/`calendar-next`, 28 x 24, SVG backgrounds) at the right; a 29 px weekday row ("Sun"); 28 px day cells (1 px transparent border, radius 2; out-of-month #767676, today border
#767676, keyboard cursor #e5ecf8, selected #0075ff bold white with a 2 px #101010 ring when it has the cursor, hover rgba(0,117,255,.3) with a black border); Clear and Today 12 px under the
grid. `State::pk_months` is the month list the drop-down opens (action `pick-month:N` sets the month and returns to the days; a month input's own list uses `month:N`). The week starts on
`first_weekday()` (ICU's rule for the locale: Sunday in the Americas, Japan, Korea, Israel, India, Thailand and a few more, Saturday in most Arab countries and Iran, Monday elsewhere).
The picker indicators are Chrome's own calendar and clock SVGs as `background-image`; the new `:-godot-dark` pseudo-class (UA sheet only, native_mask 64, true when the parent style has a dark
colour scheme) picks the white ones.

**Locale patterns** (`DateStyle` in view/form_pickers.cpp): besides order and separator, `sep2`, `trail` (text after the last field of a date: Hungarian ".", Bulgarian " г."), the joiner of a
datetime-local (a space in Japanese, Chinese, French and Swedish, ". " in Korean and Hungarian, " г., " in Bulgarian), `ampm_first` (Korean), the month and week patterns (year first or not, the
text between and after the fields) and the month names of a month input (`month_name()`: numbers for ja and zh, "N월", Hungarian and Bulgarian names; other languages keep English).
`layout_of()` puts the pattern's trailing text in the last separator, which `_sync_datetime()` now writes. The test `date, month, week and datetime-local fields take their order,
separators and words from the OS locale` holds Chrome 159's texts for 13 locales (en-US, en-AU, en-GB, en-NZ, de, nl, ru, ja, zh, ko, hu, bg). The locale is the OS's (`OS::get_locale()`),
`GODOT_HTML_UI_LOCALE` overrides it for the harnesses, `FormControls::set_datetime_locale_override()` for tests. Chrome's en-AU, en-GB, en-NZ and en-CA fields are all dd/mm/yyyy.
Not done: right-to-left languages' words, the other month name languages, month patterns beyond ja, zh, ko, hu, bg.

**Forms in vertical text.** A vertical-rl or vertical-lr field with upright characters shapes the upright runs apart with `vert` and no kerning (FormControls::_build_text(), as the layout's
`add_text_run()`), so brackets and the long vowel mark take their vertical forms. A classic `<select>`'s menu is horizontal and opens below the select whatever the writing mode (Chrome's is a
native menu): the picker has `writing-mode: horizontal-tb`, the options of a dropdown select too; a base select keeps the select's writing mode and its beside-the-select placement
(`place_popup()` checks `appearance == 2`). Not done: Latin letters in `text-orientation: upright` are measured with their horizontal advance in a field.

## Multicol leftovers (task 387)

- **`column-span: all` on a box that is not a child of the container.** The spanner may be a deeper descendant, reached through plain blocks
  (`MulticolState::splittable()`: `display: block` or `list-item`, no inline content of its own, no new formatting context, no scroll
  container, no columns of its own, not a float or out of flow); a scroll container or `overflow: hidden` box on the way means no spanner,
  as in Chrome. `layout_multicol()` finds the next spanner of a run with `find_nested_spanner(child, after)`: a run of children ends at a
  child spanner or at a spanner inside one of them, which is then laid out across the width (`lay_spanner`), and the child it is inside
  starts the next run again (`in_span`). A box that a spanner splits is laid out in parts, one in each run it reaches, with only the
  children of that part linked (`split_apply()` rewrites `first_child`, `last_child` and the `next_sibling` of the last child shown, and
  `split_restore()` puts them back) and `Box::mc_cut` set: bit 1, the part continues one above (its block-start margin, padding and border
  are in the part before), bit 2, it carries on below (its block-end edges are in the part after); `resolve_edges()` leaves those edges
  out, and `clamp_height()` does not fall back to the style's edges for a part that has neither. The run is laid out with the layout cache
  off (the cache does not know which part it is asked for). `place()` always places such a box piece by piece (never as a whole), and
  `split_merge()` puts the parts together: the box ends up with `block_fragments` of every part (the first piece has `first`, the last
  `last`, the ones between neither, so painting draws no border across the spanner), `border_rect` the union of the pieces that have a
  height, and its edges back. Journalled as a `McUndo::FRAG` that restores the pre-merge state; `Box::mc_cut` is zero outside the run.
  Parity `multicol_span_nested`, `multicol_span_nested_more`, `multicol_span_nested_boxes`.
- **A cut table's spacing and edges.** Chrome's first guess for balanced columns counts the border-spacing under the last row of a table
  that ends the set (it takes no room in a column, like the margin after the last block): `arrange()` is given
  `margin + trail_slack` as its trailing space. The rule "a cut table with edges keeps its spacing" is gone (it gave columns a few px
  taller than Chrome's). Parity `multicol_table_cut_matrix` (72 containers: 2 and 3 columns, 5 and 7 rows, three spacings, three edge
  sets, balanced and fixed height), `multicol_table_cut_edges`.
- **Layout passes and cut rows.** A change of the table-row marks (`mark_cut_rows()`) after any pass, not only the first, lays the run out
  again (up to the six passes). Parity `multicol_nested_table_marks`.
- Not done: independent fragmentation of the items of a band (forced breaks and widows inside side by side items). Chrome cuts each item at
  its own best break; the band here is cut once, where every item allows it. The way to do it: the global cut of a column is the earliest
  cut any item makes (the greedy best at or before the column's limit, a forced break taking precedence), and each item is placed with its
  own sequence of cuts (`place()` with `starts` swapped for the item's), the band's remainder in the next column being as tall as the
  earliest cut's. A fixture and Chrome reference for it is kept at `pkgK/band_items/`.

## Side by side band items are cut each on its own (task 392)

- **Which bands.** The items of a flex or grid line that overlap in the block direction (`MulticolState::collect_bands()`, outermost band only,
  `band_depth == 1`) are no longer cut once for all of them. `collect()` pushes one marker candidate (`McCandidate::band`, `y` and `prev_end`
  the band's top) and keeps the band in `MulticolState::bands` (`McBand`: its container, `bottom` = the lowest end of an item's content,
  `forced` = some item has a forced break inside it; one `McBandItem` per item with its own cut list, `top`, `end`, `nat_bottom`). Bands
  inside a band item and the cells of a table row keep the old rule (the cuts every item allows, `McIv`).
- **Stretch space is not fragmentable.** An item's own cut list leaves out the space it is stretched into past its content
  (`MulticolState::nostretch`, `last_end`), because Chrome sizes a line from what its items hold in each fragment. When the line is taller than
  every item's content (a definite track, a container with a height) the tails are real again and the items are collected as before.
- **Picking cuts.** `mc_decide()` is the choice of one column's cut, taken out of `mc_fill()` (same rules: forced break first, best appeal, the
  last good break that fits, overflow to the first place that may end it); items use it on their own list and column limit. A column that reaches a
  band that does not fit (or has a forced break) asks the band (`band_advance`): each item picks its own cut at its own limit (an item that starts
  below the column moves whole), and the column ends at the earliest of the cuts (`McBandEval`; forced if any item's is). The band is then
  *active*: the next columns start each item where it was cut (`McBandRun::starts[item][j]`, INFINITY once an item has ended) until no item needs
  a cut. Items that need no cut are passed whole. Flags (`imperfect`, `overflowed`, `shortage`) combine from the items.
- **The band ends in less flow than it took.** When the last column of a band holds less than the flow between its start and the band's natural
  bottom (the item cut earliest is not the one with most left), what follows comes up: `McShrink{at = bottom, amount}`. In `mc_fill()` that is `shr`:
  the column that ends the band has `limit + shr`, and candidates after it keep their natural y. `McFill::last_shr` corrects the last column's height.
- **Placing.** `MulticolState::apply_bands()` runs before `place()`: for each shrink, from the lowest, the container of the band and the boxes that
  hold it up to the multicol container are made shorter (`McUndo::RESIZE`) and every box after the band is shifted up (`McUndo::SHIFT`); the
  column starts and each item's starts are converted to that geometry. `place()` swaps `starts` for the item's own (`ItemPlace`) while it places
  the item's subtree, with `edge_starts` (the columns themselves) for the edges cloned ancestors repeat. An item stretched to the band has a piece
  in every column the band has (empty after its content ended) and its last piece ends where the band does; others end at most there.
- `MulticolState::column_top()`, the first top of a piece after the first, no longer reads the column's own start, which an ended item has not.
- Parity: `multicol_band_items` (from task 387), `multicol_band_after` (what follows a band: a forced break inside an item, uneven items, a grid, `align-items:
  flex-start`, orphans/widows 3, two bands in a row, balanced), `multicol_band_more` (edges and margins, a wrapping flex, grid rows, widows 4 over two
  paragraphs, `break-after` inside an item). Units: `[Multicol]` "cut each on its own", "keep their own widows", and an incremental soak.
- **Balanced columns grow when a column cannot hold the lines Blink asks of it** (task 394; `block_layout_algorithm.cc` `BreakBeforeChildIfNeeded()`, `column_layout_algorithm.cc`
  balancing loop). When a paragraph runs out of room in a column, Blink takes the lines that fit and counts the cut a violation if they are fewer than `orphans` (and, for a
  column that follows a cut, fewer than `max(orphans, widows)`: what the previous cut saw as widows is orphans here). A violating cut stretches balanced columns by the least space
  shortage and tries again, a tail shorter than `widows` that is left over by a cut that could not be moved is not a violation (the cut goes to `max(R - widows, orphans)`
  lines, which `mc_line_kind()` already ranks best). `mc_decide()` now knows how many of a paragraph's lines the column holds (`cached_fit_lines`, `cached_overflows`) and gives all of
  its cuts the orphans appeal when that is under the minimum. Chrome 159 measured over 576 single-paragraph combinations (2, 3 and 4 columns, 1 to 12 lines, orphans and widows 1 to 4: all
  match) and 648 two-paragraph ones. Fixture `multicol_widows_balanced`.
- **The block-end border and padding are a last-resort cut of their own** (task 394; `fragmentation_utils.cc` `FinishFragmentation()`, `block_layout_algorithm.cc`
  `UpdateEarlyBreakBetweenLines()`). Chrome treats the place between a block's last content and its block-end border and padding as a break (`kBreakAppealLastResort`): when the content
  ends flush with a column and the padding does not fit, the padding goes to the next column on its own (a fragment as tall as the padding, border included), unless the block holds
  a better cut that Blink found while laying it out: a break between its children, or between the lines of a paragraph that starts in this column and fits whole (one cut, after
  `max(lines - widows, min(lines - 1, orphans))` lines; a violation of orphans or widows when the paragraph has fewer lines than both ask for, which does not stretch balanced columns,
  as no space shortage is reported for it). A paragraph that goes on from the previous column offers no such cut, so its last lines stay and the padding is alone. `collect()` adds
  the cut (`McCandidate::trail`, appeal `MC_LAST_RESORT`, below orphans) after the last content of every plain block with a block-end border or padding (not a table cell or an item
  of a flex, grid or table row, not `box-decoration-break: clone`); `mc_decide()` skips the line cuts of a paragraph that continues from the previous column and gives the others
  Blink's single cut when the last cut that fits is the trailing one (`trail_only`). Balanced columns stretch for it like for any imperfect cut, so a one-line paragraph with padding
  stays in one column instead of leaving a stray column that holds only the padding. Fixtures `multicol_end_edges` (52 combinations of fixed height columns: paragraphs and blocks
  that end flush, padding, border, nested), `multicol_end_edges_cont` (a paragraph that continues, one that starts in the column, orphans and widows 1 and 3, three paragraphs),
  `multicol_end_edges_balanced` (86 balanced ones, 2 and 3 columns, 1 to 11 lines) and `multicol_end_flush` (a last child that ends at the container's edge, with padding, border,
  margin, a table, a flex box).
- Not done: balanced columns with a paragraph of two or three lines and padding after it (four combinations of the balanced fixture's sweep, for instance two lines and 6 px padding in
  two columns: Chrome 40 px with the lines in two columns, here the whole paragraph in one); a table cell or grid item with block-end padding at a column's end.
- Not done: 26 of 1024 two-paragraph combinations in 3 columns still differ (a sweep over orphans and widows 1 to 4 and 1 to 8 lines in each paragraph; the earlier 7 of 324 were the
  same family). Every one has `widows >= 2`, a first paragraph with fewer lines than `widows`, and a second with more lines than `orphans` and fewer than `orphans + widows`; ours cuts
  the second after exactly `orphans` lines (the cut Blink's line code calls perfect: `FinalizeForFragmentation()` sets `EarlyBreak(max(lines - widows, min(lines, orphans)))` with
  perfect appeal) and is one line shorter than Chrome, which keeps that paragraph whole (for instance 3 and 4 lines with orphans 3 and widows 4: Chrome 80 px, here 60). The same
  paragraph on its own, or after a first paragraph with `widows` lines or more, is cut as ours cuts it, and a spacer block of 40 to 80 px in front of it gives Chrome's taller answer
  too, so it is where the paragraph starts (the top of the second column, after a break before it) that matters, not the first paragraph's lines. The code that Blink runs for
  it (`BreakBeforeChildIfNeeded()` for lines, `FinalizeForFragmentation()`, `ColumnLayoutAlgorithm`'s stretch loop) gives the same answer as ours when read, and no rule that
  separates the 26 from the 90 in-region combinations that agree was found.

## Final optimisation pass: as fast as the Control UI (task 203)

The numbers behind each item are in its commit message; `tests/bench_vs_control/run.sh` is the benchmark.

### Paint speed: group runs, fill runs and the culling cache (task 203, worker U)

- **Canvas group runs** (`RendererCanvasRenderRD::_plan_canvas_group_run`): a run of plain canvas groups (opacity layers) draws in one pass. The plan ends a run at a group nested inside the open one; the open group's own children carry it as their `canvas_group_owner`, so only an owner other than the open one, or an item with a group of its own, is nested. (Before this fix the plan ended at every group's second child and no run ever formed.) `GODOT_NO_CANVAS_GROUP_RUNS=1` still draws every group alone, for A/B.
- **Fill runs** (`CanvasPainter::_fill_eligible()`, `_record_fill_run()`): a `PAINT_BOX` with no corner radius, no border, area of at least 128 x 128 layout px, every snapped edge on a whole device pixel (`render_scale`), and not inside a `PAINT_PUSH_LAYER` is recorded as `canvas_item_add_rect` on an item with no material, in a `Spec::fill` run of its own (no op rows; `Stats::fill_runs` counts them). The painter's shader holds every border, dash and corner case and runs at low occupancy: a 1080p page background cost 0.27 ms of GPU. The run key carries the flavour, so a change of scale (edges no longer whole pixels) is a new key and falls back to the shader.
- **Culling cache** (`CullCache`, `DisplayListContext::cull_cache`, `cull_cache_reusable`): `Builder::prepare_cull()` keeps each box's paint extent and plainness in the view's cache. An update with no layout, no restyled element and no full repaint (only a scroll or a hover) reuses it; any other clears it. `CullCache::reused` says which happened.
- **Simple shader variant** (`simple_shader_code()`, `CanvasPainter::_simple_eligible()`, `Spec::simple`, `Stats::simple_runs`, `simple_material`): `PAINTER_SHADER` marks the parts only some ops need with `//@FULL_BEGIN` .. `//@FULL_END` (the dash and dot border code, `draw_shadow`, `draw_gradient`, the op-kind switch in `fragment()` and the kind check in `vertex()`) and one line `//@SIMPLE_ONLY <code>`. The shader is plain text handed to `shader_set_code()` (the engine does not run the shader preprocessor there), so the second shader is made by dropping the FULL regions and switching on the SIMPLE_ONLY lines. A run takes the simple variant when every op is `PAINT_BOX`/`OUTLINE`/`FOCUS_RING` whose borders are none or solid, or an image, stylebox or text; the first op that is a shadow, a gradient or a box with a dashed, dotted, double or relief side cuts the run (like the fill and nearest flavours) and the following run takes the full shader. Both materials read the same data texture (`simple_material` gets the `ops` parameter wherever `material` does). The run key carries the flavour. Clip and layer masks, polygons and everything else keep the full text (`mask_shader_code()` etc. are built from `PAINTER_SHADER` as it stands, markers being comments). A new op kind that draws rows other than a plain box must NOT be added to `_simple_eligible()`. The simple shader compiles at runtime like the full one (neither is in the shader bake: the engine's baker only covers resources of the project and `ShaderRD` groups).
- **Square clips** (`CanvasPainter::_find_square_clips()`, `Spec::square`, `Stats::square_clips`): a `PAINT_PUSH_CLIP` with a rounded shape (overflow: hidden with a border-radius, no polygon, no `force_mask`) is a clip-mode canvas group with the mask shader: an offscreen pass and a mask draw per clip, which cost 0.32 ms of the HUD screen's 0.46 ms of GPU (three progress bars). `_build_specs()` first runs `_find_square_clips()`: one pass over the ops with a stack of open clips, each collecting the union of the ink bounds of what it holds (`paint_op_bounds()`; a text fragment's rect grown 2 px). On the pop, a clip whose ink (cut to the clip rectangle) overlaps none of its four corner boxes (the radii, per corner) is marked and recorded as the scissor a plain rectangle clip already is; the mask would change nothing there. Anything not bounded keeps the mask: layers, backdrop filters, shader images, outlines and focus rings, styleboxes, vertical text, text with a shadow, stroke or glyph effects; a clip holding one of them, or one that does, is not square, and an unbounded op marks every clip open around it. The spec key carries the flag, so a style change that moves content into a corner re-records the node as a mask (and back). The measure of a new kind of op that draws outside its `paint_op_bounds()` must go in the unbounded list.

### Paint cache: small boxes taken from the last display list (task 203, worker U3)

- **`PaintCache`** (`paint/display_list_builder.h`, owned by the view as `HtmlView::paint_cache`, passed as `DisplayListContext::paint_cache`; `focus_key` is the focused node and its focus state): the last build's ops (`ops`, a shared reference to the list's buffer) and, per `BoxId`, an `Entry` {`sig`, `ctx`, `begin`, `end`, `valid`}. `Builder::paint_atomic()` is now a wrapper around `paint_atomic_body()`: for a box that paints as a unit (flex and grid items, inline-blocks, overflow clips) with at most 48 boxes in its subtree it works out `subtree_sig()` (identity, tree position, geometry, scroll, text fragments of every box under it) and `cache_context()` (layer transform, group depths, inherited alpha, the visible part, the parent's box type, the build's epoch). If the entry matches, `node_flagged()` is false (the node's `dirty` byte is zero: a change at or under a node flags it and every ancestor, so one byte stands for the whole subtree) and nothing else differs, its ops are copied from `prev_ops` and the entry moves to the new list. Otherwise it paints as before and, when everything it made is portable, records an entry.
- **What may be kept** (`subtree_cacheable()`, `ops_cacheable()`): every box passes `cull_own_plain()`, no scroll container, absolutely positioned or floated box, outline, stylebox, edge colour, hidden box, image background or list marker; the ops are `PAINT_BOX/SHADOW/TEXT/PUSH_CLIP/POP_CLIP/PUSH_LAYER/POP_LAYER` with no index into a table of the list; the build added nothing to any table, no outline, no shader mark. A subtree that fails is simply painted every time.
- **Epoch** (`Builder::build()`): text rendering mode and MSDF threshold, raster scale, viewport size, `LayoutTree::full_layouts`, `focus_key`, base path, form support. A change drops every entry. A build that ran over its budget, one with find in page, text effects or an animated font size, and one with no DOM take nothing. The view empties the cache when `repaint_all` or `paint_forced` is set and when the tree is cleared.
- **Rules**: a new input of `emit_own()`/`emit_text()` that does not live in a `Box` field, the style or the node's dirty byte must be added to `sig_box()`, `cache_context()` or the epoch, or the cache keeps stale ops. `PaintCache::test_ignore_dirty` exists so that a test can show its check fails without the dirty bits.
- **Keys kept with the ops** (`PaintOp::paint_hash`, `CanvasPainter::_hash_op()`): the painter's key of an op that points at nothing outside itself (`hash_is_portable()`) is stored in the op and goes with it when the builder copies it, so the replay does not hash the glyphs of a text that did not change again.
- **Culling skipped on a page that fits** (`Builder::prepare_cull()`): with no scroll container in the tree and a document no more than `VISIBLE_MARGIN` (256 px) larger than the window on either axis, nothing plain can be farther from the visible part than the margin, so `prepare_cull()` returns before its walk and `CullCache::valid` stays false. (A grid of 500 slots that changes a few counts a frame spent about a tenth of its update on it.)
- Test hooks: `PaintCache::test_ignore_dirty` and `test_ignore_sig` (see `test_html_ui_paint.h`, "the checks of the paint cache can fail"); statistics of the last build in `PaintCache::reused / recorded / copied_ops`.

### Grid items of definite size are layout regions (task 203)

An incremental layout confines a change to a region root B: the nearest ancestor whose size no content can change (layout_engine.cpp, `layout_incremental()` step 2). A grid item used to qualify only when it was a scroll container, because its automatic minimum size reads its content. `grid_item_ignores_content()` adds the grid item whose width and height are definite px (not percent, not calc), whose min and max sizes name no content (`auto`, `none` or px), whose parent is a block-level grid with no subgrid or masonry, and that is not aligned to a baseline (its own `align-self` or the grid's `align-items`/`justify-items`): `GridLayout::contribution()` reads such an item's size alone, so nothing above it sees a change inside it.

After the region is laid out again its size and baselines are compared with the last layout's. A baseline change is accepted for a grid item (`baselines_kept`) when the parent grid takes neither of its own baselines from this item: the grid's first baseline is the first baseline of one item of the first row and its last baseline the last baseline of one item of the last row (`GridLayout::set_baselines()`), so the check is by value, the item's effective baseline against the grid's, and any item of a middle row passes while one sharing a row's baseline with the grid's falls back to the cached layout from the root (correct, only slower).

An absolutely positioned box is a region too, whatever size it takes (`positioned_stands_alone()`): nothing in the flow reads it. It is placed again by `layout_one_positioned()`, which needs two things to be what they were. Its containing block stands, being outside the region. The place the flow would have put it is gone once it has been placed, so a box that reads that place is laid out with the page: both insets of an axis `auto`, or `left: auto` with a width taken from the content (the room to the right of that place limits it). Boxes in a clip or scroller that is not their containing block, anchored boxes, a grid area and pages with cross flows go the old way as well. `LayoutTree::positioned_regions` counts them.

The only item of a fixed-size one-line row that it always fills is a region too (`flex_item_ignores_content()`): it grows and shrinks by at least 1, its minimum is px, it has no maximum width, and its height is fixed. A slider's track is one, so moving the thumb lays out the track and not the input around it.

`LayoutTree::region_layouts` counts confined layouts (regions laid out alone with the page around them kept), next to `incremental_layouts` and `full_layouts`; tests read it to prove a change was confined.

Tests: `[HtmlUI][Perf][Incremental]` "a fixed-size grid item is laid out alone" and "a content-sized grid item is not a region"; `[HtmlUI][Perf][Bench]` replays the benchmark's inventory and HUD frames and prints style and layout ms and paragraph cache hits per frame (`HTML_UI_PERF_PROFILE=bench_inventory|bench_hud` samples them for `tests/perf_profile.py`).

Tried and not kept: placing an absolutely positioned box again with `layout_one_positioned()` as its own region (needs a definite width or a left inset, its static position is read by a shrink-to-fit width). It did not move the HUD (0.126 against 0.120 ms): the HUD's layout cost is the owner rebuilds and text, not the flow above.

### Per-frame script writes and a new view's first update (task 203, CPU side)

- `HtmlElement.text_content` on an element whose only public child is a text node sets that node's text (`Dom::set_text`) instead of destroying and creating a node: the owner's child list is not rebuilt and nothing is sent to the accessibility tree as freed and created. Empty text, no child and several children take the old route (the element then has none, or one new text node). The "text" binding already worked this way.
- `StyleEngine::set_inline_property()` leaves the inline cache entry (`Impl::inline_cache`) current: while the entry's source text equals the style attribute, the call takes its declarations from the entry instead of parsing the attribute, renumbers the expanded declarations of the ones it keeps (`ExpandedDecl::decl_index`), and expands only the new declaration, with `expand_declaration(..., p_validated=true)` because `css_declaration_is_valid()` has just passed it (a longhand is not applied to a scratch `ComputedStyle` a second time). An attribute written by anything else makes the source differ, so the next update parses it as before.
- `FontResolver::clear_font_faces()` (every view's first update calls it) no longer starts the resolver over when no face was registered: the resolved chains (`cache`, `fast_cache`), the font metrics and the system font lookups stay, because `register_font_face()` clears them itself when a face is added. A table past 1,024 entries is started over (bound). The private copy of an engine font made by `emoji_sized()` (`emoji_copies`) is kept for fonts that still exist (copies of freed fonts are pruned), so adding a face no longer makes the emoji font's copy again. A new view's first update of the HUD page went from 46 ms to 7 ms in the replica (`[HtmlUI][Perf][FirstFrame]`): the emoji copy was 25 ms (opening and decoding a colour bitmap font), the metrics and system lookups 11 ms.

### Text is processed without a String allocation per character (task 203, CPU side, round 3)

- `InlineBuilder::process_text()` (layout/inline_layout.cpp) builds the white-space-processed text of a run in a reserved `LocalVector<char32_t>` and makes the `String` once; `process_char()` is the per-character switch over `white-space-collapse`. A run whose box has `text-transform: none` (and that is not under a `::first-line` with a transform of its own) skips `transform_char()` entirely: the transform used to allocate a `String` for every character, even with no transform. A run with a transform goes the long way as before. The two paths must agree: `[HtmlUI][TextPipeline]` lays text out with `text-transform: none` and with `full-size-kana` (which maps nothing in ASCII text, so it takes the long path) and compares the text, fragments, lines and rectangle over the white-space modes, tabs, breaks and a `::first-line`.
- `ViewLocalization::message_of()` and `_collapse_keep_edges()` (view/html_localization.cpp) build in a buffer too, `_escape_brackets()` returns the text when it holds no bracket, and `_is_phrasing_tag()` / `_is_atomic_tag()` compare interned `StringName`s instead of building a `String` of the tag and comparing it with 20 to 30 names for every element of every paragraph walked. These run for every changed text node (`Dom::get_display_text()`), translated or not.
- A rule for the text pipeline: never grow a `String` a character at a time in a per-text or per-frame path (`out += String::chr(c)` reallocates for each); collect into a `LocalVector<char32_t>` or reserve, then `String::utf32()`.

### An absolutely positioned box whose containing block is the page does not stop a region (task 203, CPU side, round 3)

`layout_incremental()` step 4 used to give up on a region (a fixed-size grid item, a scroll container) that held an absolutely or fixed positioned box whose containing block was outside it, and lay the page out again from the root with the cache: a tooltip shown by `:hover` inside an inventory slot (the usual game tooltip, `position: absolute` with no positioned ancestor) cost the grid's own algorithm over every cell each frame. Now, when no box above the region is positioned or makes a containing block (`establishes_positioned_cb()`, `makes_containing_block()`, `position != static`), and the page is one flow with no skipped contents (`!has_flows`, `!has_skipped`), `collect_containing_blocks()` takes the initial containing block as the outside containing block. The region is laid out as before (the flow leaves the box's static position), the containing block lists are rebuilt for the whole page (`assign_containing_blocks()`, tree order, once for all regions) and each such box is laid out with `layout_one_positioned(box, positioned_cb_rect(0))` followed by `apply_relative_offsets(box)`, which is what `layout_root()` does for the page's own list at the end of a full layout. A box that uses anchor positioning, a positioned ancestor, a transform, writing-mode flows or skipped contents still take the layout from the root. `LayoutTree::region_layouts` counts it as a region. Tests: `[HtmlUI][Perf][Incremental]` "a tooltip shown inside a fixed-size grid item is laid out with the item alone" (shown, hidden, restyled, random edits, each equal to a full layout, at least 6 of 7 edits counted as regions) and "a tooltip under a positioned ancestor is still right".

### FormControls::sync_parts() looks only at the controls the DOM logged as changed (task 203, CPU side, round 4)

`Dom` keeps a log of the nodes whose attribute (name given, removals too), text or element state bits changed since the form controls last looked: `get_touched()` (`Touch { node, name }`, at most `MAX_TOUCHED` = 256 entries), `touched_overflow()`, `clear_touched()`. `note_touched(node, name)` adds an entry without a version bump, for a writer that goes round the setters (`write_attr_quiet()` in `form_controls.cpp` writes a typed value straight into its attribute). Every other mutation (a node made, inserted, removed or destroyed, the top layer, `clear()`) goes through `_bump_unlogged()`, which sets the overflow flag, so a reader never has to know the list of mutations: anything not logged makes it start over. Only `FormControls::sync_parts()` reads and clears the log (at its end, so what it wrote itself is not a change).

`sync_parts(view, p_full)` keeps `hosts_cache`, `controls_cache` and `forms_cache` from its last full scan (`_rescan_controls()`) and, while the log has not overflowed, `_sync_host()`s only the hosts around the logged nodes (`_touch_is_local()` walks up from each: select, input, textarea, progress, meter that are not internal parts) and `update_validity()`s only those controls; the form of a control whose `:invalid` flipped gets its `:invalid` recomputed. It scans everything when the log overflowed, the cache is not valid, `p_full` (the style was rebuilt in full), or a logged change can reach other controls (`_touch_is_local()` returns false): the node is a `form`, `fieldset`, `datalist` or `legend`, an input of kind radio (its group), the attribute is `name`, `form`, `list` or `type`, or the node sits inside a `datalist`. A part's own `style` attribute (written by `sync_parts()` and `fit_parts()`) is not a change. The select whose picker opened or closed (`popup_node` against `popup_synced`) is synced too. A new rule that makes one control's output depend on another control must be a `false` in `_touch_is_local()`. Counters for tests: `get_sync_hosts()`, `get_sync_full_count()`, `get_sync_incremental_count()`. Tests: `[HtmlUI][Forms][Sync]` in `tests/test_html_ui_form_sync.h`.

Note (unchanged behaviour, found while testing): a `fieldset[disabled]` does not take its controls out of validation; `will_validate()` reads each control's own `disabled`.

### A click does not run a pass before the handler (task 203, CPU side, round 4)

The press of a mouse button set `:active` and `:hover`, and then `_focus_node()` asked for the pending style and layout pass before checking that the target can take focus; the release asked for the same pass because the press had left the DOM version changed. The handler (a `click` listener) therefore waited for a full pass (0.14 to 0.3 ms) that the next frame runs anyway. Now `Dom::get_content_version()` counts every mutation except a change of element state bits, and `_mouse_button()` takes it after the press's own pass: `_focus_node(node, visible, p_update)` runs the pending pass only when a `pointerdown`/`mousedown` listener changed the page since (`HtmlView::focus_node()` still always does). `HtmlView::press_settled_version` is `Dom::get_version()` as the press ended; a release with that same version, an unchanged size and no pending sheets, forced layout or full style hit-tests the layout the press did and skips its pass too. A change of the page between press and release changes the version, so the release gets its pass (and the click goes to the common ancestor of the new layout's target). Tests: `[HtmlUI][Input][ClickCost]` in `tests/test_html_ui_click_cost.h` (counts passes through `get_paint_stats()["updates"]`).

### HtmlInputDevice::actions_for_event() asks only the actions with an input of the event's kind (task 203, CPU side, round 4)

Every key, joypad, touch and mouse button event went through `_route_input_actions()`, which asked `InputEvent::is_action()` of every action of the project (a hash lookup, a cast and a walk over the action's inputs each, about 13 us for the 90 default actions, 11% of a click). It now walks `InputMap::get_action_map()` and asks only the actions that have an input of the event's own class (key, mouse button, joypad button, joypad motion, screen touch); any other event class, such as `InputEventAction`, is asked of every action as before. The result, and its order, are the same. Test: `[HtmlUI][Input][Actions]` in `tests/test_html_ui_actions_for_event.h` (against asking every action; mutating the kind test fails it).

### System environment cache (task 203)

`HtmlUI::SystemEnvironment` (`view/html_system_env.{h,cpp}`) holds what the display server answers about the system for every
`HtmlView` of the process: the colour scheme, reduced motion, high contrast, reduced transparency, touch-only (`Global`), and per
window the screen, its scale, safe area, rect and the title bar margins (`WindowEnv`). Views read it in `_make_environment()` and
`_fill_env_vars()`; a view never asks the display server itself.

- Asked once for the process (the first read), again after `SystemEnvironment::invalidate()` and by `tick()` about every 10 s
  (`HtmlView`'s internal process calls it, the first view of a frame does the work), one question a frame: all at once they are a hitch
  of about 1 ms on Linux (two D-Bus calls, several X11 round trips). Entering a tree asks nothing.
- `invalidate()` is called on `NOTIFICATION_WM_DPI_CHANGE` and when ThemeDB's `theme_variant_changed` fires (the system's colour scheme
  is what moves it). NOT on `NOTIFICATION_THEME_CHANGED`: every view gets that on entering the tree.
- `get_serial()` moves when an answer differs from the one before. A view that sees it move (internal process) queues an update; the
  env() variable map is keyed on it.
- A window entry is asked again when the window leaves the screen rect it was last seen in (moving or resizing inside it asks
  nothing); entries of closed windows are dropped at the next poll. A view in an embedded window uses the main window's entry.
- Why not the display server's own theme callback: it is a single slot, ThemeDB owns it in a game and the editor in the editor.

`css_motion_styles_differ()` compares the five offset-* longhands by value (initial boxes and a shared box first), taking only what
the serialisation shows into account (the written coord-box, `percent_unit`).

### Cheap per-update passes, form text and click events (task 203, wave 1, W2)

- **Whole-page passes skipped when the page has nothing for them.**
  - `StyleResult::may_have_content_visibility` (true by default; cleared by the style engine's full restyle, set by
    `StyleResult::note_style()` whenever a stored style has `content-visibility` other than visible or an auto
    `contain-intrinsic-size`, including the animation overlay) gates `LayoutEngine::collect_content_visibility()`. It is sticky until the
    next full restyle, never cleared by a single change.
  - `Dom::has_seen_media_or_slot()` (sticky: a `<godot-slot>`, `<video>`, `<iframe>` or `<lottie>` was created, or any `src` mentions
    `.json` or `.lottie`) gates the tree walk of `HtmlView::_position_slots()`. Everything else the function does still runs.
  - `Builder::build()` reserves `out.ops` at the size of the last list (plus 1/16) instead of growing it from empty.
- **Form text is shaped again only when something it is shaped with changed.** `FormControls::State::ShapeKey` (resolved font chain,
  font size, line height of a textarea, writing mode, text orientation, text wrap mode, `wrap="off"`) is compared in `_build_text()`
  with the text, the textarea's width and the box's own paragraph; a layout alone no longer reshapes (`p_fresh` is gone). A box the
  layout made new has no paragraph of the control's (`!mine`) and is shaped as before. `prepare()` keeps `text_boxes`, the boxes of the
  text controls, and looks for them only when told a layout ran (or the tree is another one).
- **A pointer event nothing can see is not built.** `HtmlView::_fire_mouse()` asks `_event_wanted(type)`: a connection to
  `html_event`, a listener of that type on any element (`listener_counts`, kept by `add_listener()`, `remove_listener()` and
  `_drop_listeners()`), or, with `script_handlers_enabled`, an `on:<type>` attribute that any element has ever had (`Dom::has_seen_on_attribute()`,
  sticky). Otherwise it returns true (not prevented) after the `<lottie>` pointer hook, which still runs. Checked for every event, so a
  listener added while a click runs gets the events after it. `_event_names()` caches the `StringName`s of a type and its `on:` attribute
  (bounded at 256 types); `_fire_mouse()` and `_event_wanted()` take a `StringName` (`SNAME()` at the call sites). Only pointer and mouse events are skipped; `_fire()` and `dispatch_event()` are unchanged.
- **One hit test per pointer event.** `HtmlView::_hit_box()` memoises `LayoutTree::hit_test()` for the scrollbars' `_bar_hit()` and
  `_node_at()` inside `_mouse_button()` and `_mouse_motion()` (a `HitMemoScope`), valid while the DOM version, the layout counters, the style
  stamp and the document scroll are as they were.
- Tests: `[HtmlUI][Input][ClickEvents]`, `[HtmlUI][Dom][MediaSeen]`, `[HtmlUI][Forms] a layout that moves a text control ...`,
  `[HtmlUI][ContentVisibility] a page that asks for none ...`; `HtmlView::get_mouse_events_made_for_test()`. The parked micro-benchmark
  is `[HtmlUI][Perf][Input]` (`tests/test_html_ui_input_cost.h`).

### Box interiors drawn apart from their rings (task 203, synthesis H)

The painter's shader holds every border, dash and corner case, runs at low occupancy and costs about 3.5 times a plain rectangle a
pixel, so a box that is mostly plain background (a card, a row, a panel, a button) is split: the part inside every corner's curve and
border, snapped inwards to whole device pixels and a pixel more where a curve or border begins, is a plain rectangle of an item with
no material, and the shader draws only the ring around it.

- `CanvasPainter::_box_interior(op, rect)`: the interior of a `PAINT_BOX` (layout px, edges on device pixels). Corner insets are
  `border + 0.2929 * (radius - border)`, the point of an ellipse at 45 degrees, so a circle gets its inscribed square. False when the box
  has no colour, snaps to nothing, `split_boxes` is off, or the interior is under `INTERIOR_MIN_AREA` (256 device px squared).
- `_build_specs()` decides per op (`hoisted[i]`): the op is hoisted when `_box_interior()` holds, no unsafe layer is open
  (`_layer_keeps_pixels()`), and nothing drawn after the span's companion and before the op reaches its interior (`run_ink`, from
  `_ink_bounds()`: text with no stroke, shadow, effect or vertical flow, boxes, images, gradients, shadows; anything else makes the rest
  of the span unbounded and nothing more is hoisted). A hoisted op's key mixes `render_scale`, so a change of scale re-records.
- A span is the runs between two groups (clip, layer, backdrop, shader image). Its first run with a hoisted op gets a companion
  `Spec` (`fill` and `interiors`, `Stats::interior_runs`) placed before that run, covering `[op_begin, op_end)` of every run of the span
  from there; its key chains the hoisted ops' keys only, so text changes do not re-record it. `_record_fill_run()` draws each
  hoisted op's interior with `canvas_item_add_rect`.
- `_draw_box(op, snap, interior)`: a hoisted box writes its one op row as before, and draws up to four strips (`_ring_strips()`:
  the box's quad, a pixel bigger than the box, minus the interior, sharing the interior's edges exactly) instead of one quad. Where the
  interior is the box itself (a plain rectangle on device pixels) there is no ring and no row.
- **A chunk alone in its bucket** (`BucketSlice::alone`: a chunk that changes by itself, a piece of a cut panel, a layer's, a clip's or a
  scroller's own boxes) shares its interiors' run with nothing, so splitting it costs a draw call or two of its own. It is drawn in one
  piece (`BucketSlice::whole`) while its interiors come to less than `LONE_INTERIOR_AREA` (16384 px of layout, `_draws_whole()`); a box
  that grows or shrinks past that is grouped again. bench_vs_control draw calls a frame: HUD 54.3 -> 39.9 (Control 40), settings
  111.9 -> 104.4 (Control 105). Test: `[HtmlUI][Paint][Chunks]` "a small box alone in its item ...".
- `_layer_keeps_pixels()`: a plain layer (no viewport, material, filter, mask, group picture or fade) whose transform is a translation by
  whole device pixels (a scroll position) no longer stops fill runs and interiors for what it holds; any other layer still does. (A
  version that also hoisted under layers that scale, turn or fade, with the interior kept off the edges by a margin, was measured on the
  transitions screen and gained nothing: that screen's GPU time is the canvas groups, not the boxes. The patch is in the task's scratch.)
- The shader returns the background early for pixels more than the largest radius or border plus one anti-aliasing width inside
  the box (`v_ih`, a flat varying from the vertex stage), for boxes that are still drawn whole.
- Tests: `[HtmlUI][Paint]` "the interior of a rounded or bordered box ..." and "a run of box interiors is recorded as a fresh paint
  records it"; pixel fixture `box_interior_split`; `set_split_boxes(false)` is the control.

### Code shaders in the export bake (task 203)

HtmlView builds its shaders from code (`RenderingServer::shader_set_code`): the painter's ten (full, simple, mask, mask layer,
blend, picture, the two projections, the two filters), the view transitions' two, and HtmlView3D's four spatial ones (task 1207
added the colour vision filter to the canvas ones, and the quad of an item dragged off an HtmlView3D to the spatial ones). A shader
made that way is not a project resource, so the shader baker's scan of the project never found them: the first HTML frame of a web
export compiled each from GLSL in wasm (a stutter, and on WebGPU a synchronous pipeline compile on the GPU process's main thread).

- **One list.** `CanvasPainter::get_shader_codes()`, `ViewTransitions::get_shader_codes()` and `HtmlView3D::get_shader_codes()`
  list `(name, code)` of every shader the module can create. They read the same code sources the runtime builds from (the painter
  keeps one table, `SharedShader`, and `shared_shader_code()`, `ViewTransitions` uses `OVER_SHADER_CODE` and `PAIR_SHADER_CODE`,
  and `HtmlView3D` uses `_shader_code()`), so a list entry and the shader a view uses cannot drift. A new code shader goes in that
  table or in one of those functions, never inline at its first use.
- **No baker change.** `HtmlUIExportPlugin::_export_begin()` makes each listed shader in the editor (canvas ones with
  `shader_create_from_code`, HtmlView3D's as `Shader` resources) and `_export_end()` frees them. The baker's "all-versions sweep"
  (`ShaderBakerExportPlugin::_begin_customize_resources()`, on for a platform with target capability overrides: WebGPU) bakes every
  version of every `ShaderRD` it has met, which now includes these. The cache key of a baked shader is its code (`ShaderRD`'s
  version sha1) and `GODOT_SHADER_TOOLCHAIN_ID`, the code being the one the exported game asks for, so **templates needed no rebuild**
  then (nothing under `editor/export/shader_baker` or the other inputs of `shader_toolchain.py` was touched; the compile results
  below changed that). Only a web export with `shader_baker/enabled` makes any; native platforms bake what the project's resources reach.
- **The project's own `.gdshader` files** (task 1208): no material holds a shader that a stylesheet names, so the baker's walk
  missed it (about 150 ms at first use on the web). The same scan of the editor's file system collects the `.gdshader` paths that
  stylesheets and pages write, and scripts and scenes that also write `godot-material`, `godotMaterial` or `shader(url`
  (`find_file_references()`, which `find_svg_references()` now uses too); `_export_begin()` asks each canvas one for its RID and
  `_export_end()` lets it go. A path that is put together at run time is not seen. This also runs with the setting at Always, which
  makes the plugin read every file.
- **Compile results** (task 522): a baked canvas shader still ran `ShaderLanguage` and `ShaderCompiler` at its first use (about 6 ms of
  the painter's two, most of it the browser compiling that code's WebAssembly on its first call), because only `ShaderRD`'s variants
  were baked. While the plugin makes the canvas shaders for the bake it records each compile (`ShaderCompileCache`,
  `servers/rendering/shader_compile_cache.h`: `GeneratedCode`, the uniform table and the blend mode and usage flags
  `CanvasShaderData::set_code()` keeps) and adds them to the pack as `res://.godot/shader_compile_cache.bin`, keyed by the sha256 of
  the shader text and stamped with `GODOT_SHADER_TOOLCHAIN_ID`. `set_code()` takes a hit instead of compiling; the text it then hands
  `ShaderRD` is the compile's own, so the variants baked from the editor's compile are the ones found. The toolchain id now covers
  `shader_language`, `shader_compiler`, `shader_types`, the cache and `renderer_canvas_render_rd.cpp`, so templates built before this
  change need rebuilding with their editor, and one from a commit where those files differ loads no results (it compiles, as
  before). Shaders with `#include`s or global parameters are never recorded. Test: `[Servers][ShaderCompileCache]`.
- **Setting** `html_ui/export/bake_shaders`: Automatic (0, default), Always (1), Never (2). Automatic scans the editor's file system
  once: a `.html`, `.htm` or `.css` file, or a `.gd`, `.gdb`, `.cs`, `.tscn` or `.tres` (up to 4 MB) that names `Html`,
  `StyleBoxCss` or `ThemeStylesheet`, makes the canvas shaders; naming `HtmlView3D` also makes the four spatial ones (the scene
  shader has many variants and is the costly part). Binary `.scn` files (and text files over 4 MB) are not read: a project that
  builds an HtmlView only in one sets Always.
- Variant pruning applies as to any shader (the baker's group requirements); the painter's shaders add the canvas shader's
  variants per version to the export's bake and shader pack.
- Test: `[HtmlUI][EditorTools][BakeShaders]` (the list), and `webgpu_tests/html_shader_bake/run.sh` (a real web export five ways
  and a Chrome run; see its header).

### The user-agent index is shared (task 203, wave 2)

Every view used to register the built-in sheet (about 350 rules) into its own rule index in `rebuild_index()`: expand each
declaration, bucket each selector, give each selector its sharing leaves and invalidation sets. That was 2.6-3.5 ms of every first
frame and 440-516 KB of every view, whatever the page.

`StyleEngine::Impl::UaIndex` is that work done once per process, per quirks flag (`shared_ua_index()`, built under `ua_index_mutex`,
freed by `release_shared_sheets()` before the sheets it points into). It holds a `RuleIndex` (sets, selectors, buckets, empty rules,
the pseudo-element lists) and what registering the sheet leaves in the view's other tables: the `has_*` flags, `next_seq`, the
sharing leaves (`fp_*`, numbered from 0, so the author's leaves follow them), the invalidation tables, `state_sets`, `has_entries`.
Immutable once built.

- A view keeps its own `RuleIndex rules` (the author's sheets only). `rebuild_index()` clears it, then `adopt_ua_index()` copies
  the tables the index carries (small: a few dozen entries each) and the author's sheets register on top, so leaf numbers,
  `next_seq` and the flags come out exactly as when the sheet was registered per view.
- `each_match()` visits the shared index and then the view's own, one bucket kind at a time with the shared one first, which is the
  order of the old single index (the styles inspector lists rules in match order). A `Winner` may point into the shared index
  (`DeclSet`, `ExpandedDecl`): it lives as long as the process's sheets.
- Nothing in the sheet depends on the view: no viewport reads (viewport-dependent `@media` queries or viewport units), `@layer`,
  `@scope`, `@container`, `@keyframes`, `@position-try`, `@font-face`, `@property`, `@counter-style`, `@view-transition`, or `url()`
  base (its `ExpandedDecl::base_path` is null, so the cascade uses the view's own). `build_ua_index()` registers the sheet into a
  scratch engine and checks those conditions; if it ever fails (someone adds such an at-rule to `ua_stylesheet.css`) it prints an
  error and the views register the sheet themselves, which is slower and correct. The test `[HtmlUI][UaIndex]` fails on that too.
- The sheets and their index are not parsed and registered at start-up: `style/ua_snapshot.bin` holds the result (the parsed
  sheets, and the `UaIndex` of standard mode and of quirks mode, whose first rules are the standard index's) and
  `UaSnapshot::read_standard()` / `read_quirks()` (`style/ua_snapshot.cpp`) read it back, 5 ms to 1.3 ms natively and about 18 ms to
  5 ms on the web (task 556). The engine itself writes the file (`tests/ua_snapshot/regenerate.sh`; one function per structure serves
  both directions), `css_properties_gen.py` embeds it as `ua_snapshot.gen.h` when it carries the SHA-256 of `ua_stylesheet.css`,
  `ua_media.css` (both as embedded, without their comments: `embedded_css()`, task 820; a comment keeps its line breaks, so line numbers match the file) and `properties.json`, and warns and leaves it out when it does not, so a stale file costs the old start-up time and
  never a wrong style. Change the sheets, the quirks text (`ua_sheet_source()`), `properties.json` or what the parser or the indexing
  makes of them, then run `regenerate.sh` and rebuild: `[HtmlUI][UaSnapshot]` fails on a stale file, and compares what is read back
  with a fresh parse field by field (selectors, specificity, order, expanded declarations, buckets, sharing leaves, invalidation
  sets). A pointer into a sheet is written as its place in a fixed walk of the sheet's selectors, so the snapshot holds no addresses.
  `fp_leaf_index` keys (which hold an address) are made again on reading. A new field in `UaIndex`, `DeclSet`, `ExpandedDecl`,
  `Selector` or `SimpleSelector` needs a line in `ua_snapshot.cpp` and the test's `index_text()`.
- `StyleEngine::set_user_agent_index_shared_for_test(false)` makes one view register the sheet itself (the old path): the tests
  compare the two, every computed value, the matched rules in order, the sharing counts, in standard and quirks mode.
- `expand_declaration()` checks a declaration against one scratch `ComputedStyle` owned by the engine (two: one for shorthand
  parts) instead of constructing a 6 KB style for each declaration; author sheets, inline style and hints share the saving too.

### Work follows what changed: the dirty list, layout lists and regional overflow (task 203, wave 2, X2)

Stage 1 of the model in the Control study (L1): a frame's cost follows what changed, not the size of the page.

**The dirty list (`dom/html_dom.h`).** Every write of `Node::dirty` goes through `Dom::_set_dirty()` (or the public
`Dom::add_dirty_bits()` for the style engine's `DIRTY_SUBTREE_STYLE` marks), which appends the node to `Dom::dirty_nodes` the
first time its byte is not zero (`Node::in_dirty_list` says it is there). The list is a superset: the style stage clears its own
bits and leaves the node listed; `Dom::compact_dirty_nodes()` drops entries with a zero byte (and freed nodes) and clears the
flag. A freed slot keeps its flag across `Node()` (its entry is still in the list), so a slot reused before a compaction is
listed once. The rules for a new writer: never assign `dirty` bits except through `_set_dirty()`/`add_dirty_bits()` (clearing
bits through `get_mut()` is fine); `Dom::dirty_list_complete()` is what the test asks.

Consumers: `HtmlView::_scan_and_clear_dirty()` (both calls per update; the clearing call compacts the list afterwards) and the
owner search at the top of `LayoutEngine::layout_incremental()`, which collects the candidates once (sorted by node id, as the
old scan found them, so boxes are rebuilt in the same order) and reuses them across its demotion rounds.

**Flags made when the tree is built, not found by scanning boxes.** `LayoutTree::has_collapsed_tables` (the old loop over
every box before an incremental layout; set by `build()`, cleared by `clear()`), `LayoutTree::sticky_boxes` (ascending box
ids; `build()` fills it, an incremental rebuild appends; `undo_sticky_offsets()` and `apply_sticky_offsets()` walk it, and
`apply_sticky_offsets()` skips a dropped box, which has no style), `StyleResult::may_have_flows` (like
`may_have_content_visibility`: set by `note_style()`, cleared by a full restyle; `assign_frames()` scans styles only when it is
set). `HtmlView::_apply_scroll_offsets()` walks `LayoutTree::scroll_containers`, not every box.

**Whole-box loops that wait for a flag.** `FormControls::place_resizers()`, `TextFx::sync()` and the text-control box search of
`FormControls::prepare()` each walked every box on every layout. `StyleResult::may_have_resize` / `may_have_text_fx` (set by
`note_style()`, cleared by a full restyle) and `Dom::has_seen_text_control()` (an `<input>`, `<textarea>` or `<select>` was
created) say when there is nothing to find; `place_resizers()` still runs while resizers are out, to take them away.

**Regional scrollable overflow (`layout/layout_engine.cpp`).** `compute_overflow()` is split: `overflow_of_box()` settles one
box (ink, `hit_ink`, scroll size and minimum) from its children's stored `Box::overflow_ink` and `Box::hit_ink`, and the
recursive `compute_overflow()` calls it children first. A full layout still runs the whole walk (`FlowCtx::finish_page()`).
After a confined layout (`layout_incremental()` step 4, `done`, a page of one flow: `!has_flows`), `FlowCtx::finish_regions()`
walks the laid-out region roots only, then goes up each root's ancestors with `overflow_of_box()` and stops at the first box
whose `overflow_ink` and `hit_ink` are what they were (Control's stop-when-equal rule; a root whose `overflow_ink` and `hit_ink`
did not change does not start an ancestor walk at all, its border box, `rel_shift` and margins being unchanged by definition of a
region). All regions are settled before any ancestor, so a box above two of them sees both. `scroll_containers` loses the entries
inside the regions (and boxes the rebuild dropped) and takes the ones the region walks find, so its order differs from a full
walk's (it is a set; the content-visibility pass hashes it in order and at worst judges once more). `document_scroll_size` and
`boxes[0].scroll_min` come from box 0's stored ink (`settle_document_overflow()`). `LayoutTree::regional_overflow = false` makes
every layout take the full walk.

**Inks relative to the box, and the subtrees the cache kept (board task 413).** `Box::overflow_ink` and `Box::hit_ink` are kept relative to
`border_rect.position` (`ink_rect()` and `hit_rect()` give them in view space), so a subtree that only moved still holds them. The
incremental layout of the page (`layout_incremental()` step 5) then has `compute_overflow()` leave alone a box that the cache answered for
in this pass (`hit_pass == cache_pass`, not laid out again) instead of walking its subtree: a grid track that grew moves a thousand cells,
and the walk of every box under them was a third of the layout. Not when the box is or holds a scroll container (`Box::scroll_below`: the
list wants them), when it is a multicol container (its columns cut what is in it), when its border box has another size than when its inks
were settled (`Box::ink_size`: a flex or grid parent stretched it after the cache answered), or on a page with vertical flows or
anchored boxes. `LayoutTree::overflow_boxes` says how many boxes the last layout worked out. `LayoutDamage` takes more than 256 marked
boxes in such a layout (a fifth of the boxes, `LayoutDamage::limit`), and answers `mark_*()` from a per-box byte rather than a walk of its
lists, so the display list rebuilds the chunks of the cells that moved and keeps the rest.

**The scroll range after a transform (board task 495).** A change between two transforms lays nothing out, but it moves what the
element adds to the scrollable overflow above it. `css_diff_styles()` says so with `STYLE_DIFF_MOVED`, the style pass lists the element
(`Dom::mark_transform_moved()`), and `LayoutEngine::refresh_moved_overflow()` runs `overflow_of_box()` from it upwards until a box stays
as it was. A running animation or transition is listed once, when it comes to rest: Chrome follows every frame, which here would read
every box beside each ancestor for every element that moves.

`collect_content_visibility()` follows the same rule: after a regional last pass (`LayoutTree::last_layout_regional`,
`last_regions`, reset by every pass) it drops the `cv_boxes` entries inside the regions (and dropped boxes), walks the regions
again and recomputes `has_skipped` / `has_cv_auto` from the list; any other pass collects in full.

Tests: `[HtmlUI][Parse]` "Dom: the dirty list holds every node with a dirty bit, once, and only what changed";
`[HtmlUI][Perf][Incremental]` "a region layout settles the overflow a full walk settles" (run from the repository root; compares
scroll sizes, `scroll_min`, `hit_ink`, `overflow_ink`, the scroll-container and content-visibility sets and the document size with
a full layout after every edit; includes sticky put back, a clipping slot, a perspective parent, a transform, an inner scroll
container, content-visibility boxes); "a page with a collapsed table lays out in full". `compare_trees()` of the existing
incremental tests now compares the same fields. Each gate was shown to fail with a mutant (`finish_regions` not propagating,
not stopping on `hit_ink` alone, not dropping scroll-container or content-visibility entries, a dirty list that never lists,
a candidate list that skips nodes, collapsed tables not flagged, `undo_sticky_offsets()` skipped, `may_have_flows` never set).

### Row-only updates, cuts around changing ops and recycled items (task 203, synthesis F)

A painter run used to be keyed by the hash of all its ops, so one changed op freed the run's canvas item and recorded the whole
run again, texts included. The changes below keep that to what changed.

- **Two keys per run.** `Spec::key` / `Node::key` is the run's canvas commands: the op kinds, the quads' rectangles, texts,
  textures and the run's flags (`_hash_op_commands()` hashes a shader-run box, outline or focus ring by its snapped rectangle,
  plus for a hoisted box its interior and `render_scale`, and hashes a shadow by its rectangle, visibility, `inset`, offsets,
  blur and spread; every other op, and every op of a plain-rectangle run, hashes in full). `Spec::rows` / `Node::rows` is the
  contents of the op rows (the full hash of those same ops). A node matches on `key`. When `rows` differs, `_rewrite_rows()` runs
  the box and shadow draw functions with `rows_only` set (`_run()` returns no item, `_draw_quad()` adds nothing), so the rows are
  written again in place from the node's own row range and the next `_upload()` sends them: no server call, no item touched
  (`Stats::rows_rewritten`). A different number of rows is a command change: the run is recorded again. A hoisted box's interior
  rectangle (the companion run) keys on the interior and the colour only, so a change of border colour (or a radius change that
  keeps the snapped interior) leaves it alone. Content-defined run cuts use the commands hash, so a colour change cannot move a
  cut.
- **Cuts around changing ops (`_track_ops()`).** Each replay hashes the ops the display list built anew (`PaintOp::paint_hash == 0`;
  the others come from the paint cache with their hash) and compares with what the same place of the same box drew last time
  (`op_track`, keyed by the DOM node of the op's box, op type, text fragment and the ordinal among consecutive ops of those). An
  op that differs is stamped `PaintOp::paint_hot` with the replay number and counts as hot for `HOT_QUIET` (120) replays; the
  stamp travels with the op's cached copies. `_build_specs()` gives each group of hot ops a run of its own (consecutive hot ops of
  one DOM node, such as the lines of a paragraph, are a group; a run ends before and after it, `Frame::hot`), so a text that
  changes every frame, or one of several that take turns, sits in a run of its own and its neighbours keep theirs. Shader-run
  boxes, outlines, focus rings and shadows are compared by their commands hash, so a colour-only change (a row rewrite) cuts
  nothing. Cuts are skipped when there are more than `HOT_OPS_MAX` (48) groups of hot ops (an animation of everything gains
  nothing from them and would only add items) and come back at half of that or fewer (24), and the first replay of a page tracks
  nothing. After the quiet period the cuts merge back (one run is recorded again). `CanvasPainter::set_hot_cuts(false)` turns it
  off, which the tests that compare an edited tree's digest with a fresh one's need (the tree's shape then depends on the edit
  history).
- **Recycled items.** The runs a replay would free are kept (their rows are released at once) and the runs it would create take
  them in order: `_recycle_run()` does `canvas_item_clear()`, resets material and filter if they differ, and records the run
  (`Stats::recycled`; `created` still counts every run recorded, `freed` only items freed). Spares nobody takes are freed after
  the loop.
- **Scissor clips resized in place.** A clip drawn as a scissor (`_clip_is_scissor()`: no rounding, or `square`, no mask or
  polygon) has `Spec::loose`, its key without the rectangle, and `Spec::params`, the rectangle's hash. `_reconcile()` first
  matches by exact key as before; the specs left over are then paired, in order, with unmatched old nodes of the same `loose` key,
  and `_apply_clip()` gives the item the new custom rect (a progress bar's overflow clip keeps its item and its children when its
  width changes). A rounded clip drawn as a mask is still recorded again on a resize.
- **MSDF fonts** are resolved once per style per replay (`msdf_resolved`), not once per drawn fragment.

Not done: uploading only the dirty rows of the ops texture. The server only has `texture_2d_update()` for a whole image, so that
needs an engine API (a partial update) outside this module.

### No computed style for `display: none` subtrees (task 400, part A)

Every element inside a `display: none` subtree used to store a full `ComputedStyle` (6,152 bytes) in `StyleResult::styles`,
though nothing lays it out or paints it. On the `tooltips` screen, 600 of 1,204 elements sit inside hidden tooltips; skipping
them saves 5,383 KiB of static and heap memory on `tooltips` (static ratio to `Control` 1.75 down to 1.01, heap ratio 1.39
down to 0.82).

- **Skip descent in `StyleEngine::update()` (`style/style_engine.cpp`).** The `display: none` element itself still gets its
  own `ComputedStyle` slot (so every reader sees `display == DISPLAY_NONE`), while its pseudo-elements are skipped (any
  existing ones have their `PseudoStyle::style_index` set to `-1`) and `update()` does not descend into its children. When an
  element transitions from displayed to `display: none`, or when a full restyle sees a `display: none` subtree with live
  animation, container or `@starting-style` state, `clear_hidden_subtree()` clears every descendant's `style_index`, pseudo
  styles, container query registration (`containers`), `@starting-style` `styled_once` entry and CSS animations and transitions.
  When a previously styled subtree is moved under an already-hidden element (`DIRTY_CHILD_STYLE | DIRTY_CHILDREN_CHANGED`),
  `clear_hidden_subtree(..., true)` walks only styled or dirty nodes under it. When the element becomes displayed again,
  `display` changed and every descendant has `style_index == -1`, so `update()` styles the whole subtree anew.
- **Animations and transitions (`style/style_animation.cpp`, `style/style_script_animation.cpp`).** Per CSS Animations 1 and
  CSS Transitions 1 and 2, `display: none` terminates running CSS animations and cancels CSS transitions (`cancel_css_animations()`,
  emitting `cancel` animation events), unless an active `transition-behavior: allow-discrete` transition on `display` keeps the
  displayed value visible while leaving. `note_container()` runs after `anim_style_changed()` and `anim_refresh_custom()` so an
  exiting element stays a query container until it actually hides. Inside `anim_update_element()`, flipping displayed `display`
  to `DISPLAY_NONE` (when an `allow-discrete` exit ends) clears pseudo styles and descendants using a deferred erase list so
  `animate()` never mutates `I.anims` during iteration; flipping from `DISPLAY_NONE` (a delayed `allow-discrete` enter) marks
  `DIRTY_STYLE | DIRTY_CHILD_STYLE` so the next `update()` styles the subtree. Script Web Animations (`ElementAnim::scripts`)
  remain active and continue ticking, finishing and firing events when `style_index < 0`, and `get_animation_properties()`
  falls back to `ScriptAnimation::source` when keyframes have not been rebuilt yet.
- **On-demand resolution (`StyleEngine::compute_on_demand()`).** Readers that may query a style inside a `display: none`
  subtree compute it on demand without mutating `StyleResult` or `Node::style_index`: walk up to the nearest styled ancestor,
  build a local `AncestorFilter`, cascade down the unstyled chain (including customizable `<select>` `::picker(select)`
  inheritance, body overflow propagation, active script Web Animations and optional `PseudoElement`), and restore
  `I.root_font_size`. `StyleResult::engine` carries a non-owning `const StyleEngine *` set by `update()` for callers that only
  receive a `StyleResult`. Callers using this path: `StyleEngine::get_computed_value_text()`, `StyleEngine::compute_part_style()`,
  `HtmlElement::get_computed_styles()`, `HtmlElement::get_default_computed_properties()`, `Inspector::serialize_element()`,
  `HtmlAnimation::commit_styles()`, `paint/svg_raster.cpp` (`svg_serialize_reference()` for `<mask>` including CSS `mask-type: alpha`
  and `<clipPath>`, `svg_serialize_inline()` for `<use href="#id">` into hidden `<svg>`/`<defs>`), `layout/transform_context.cpp`
  (`svg_target_is_rendered()` for `offset-path: url(#id)` under `<g style="display: none">`), and `view/html_accessibility.cpp`
  (`is_block_level()`, `own_hidden()`, `pseudo_text()` when `aria-labelledby`/`aria-describedby` reads hidden content, plus
  `owner_exposed()` using `is_hidden(e, true)`).
- **Tests:** `StyleEngine::set_skip_hidden_subtrees_for_test(false)` forces the old full-tree styling for equivalence checks.
  `[HtmlUI][HiddenStyle]` (`tests/test_html_ui_hidden_style.h`) verifies stored style counts, hide/show/reparent clearing,
  layout/display-list/computed-style equivalence across nested hidden subtrees, inheritance, custom properties, `:has()`,
  siblings, counters, `allow-discrete` transitions and `@starting-style`, CSS animation cancellation and restart, Web
  Animations and `commit_styles()`, and every on-demand reader.

### Pooled computed styles with copy on write (task 400, part B)

`ComputedStyle` is 6,152 bytes, and `StyleResult::styles` used to hold one per element, plus a second copy of every style class in the
sharing table (`shared_styles`). On the benchmark pages that was 27 to 74% of an `HtmlView`'s static memory. Now elements whose
styles are equal are on one slot of a pool, and a style is copied only when an element has to change a shared one.

- **`StylePool` (`style/computed_style.h`, `.cpp`).** `StyleResult::styles` is a table of slots, `{ComputedStyle *style, refs, klass,
  keyword, uses_customs, donor, share_key, parked}`; `Node::style_index` (and `PseudoStyle::style_index`) are slot ids. Each style is its
  own allocation, so **a slot's address never moves** (the old `Vector` reallocated: `update()` had to mark the root dirty when it did,
  and `LayoutTree::retained_styles` compared `styles.ptr()`; both are gone, `retained_epoch` compares `StylePool::epoch()`, which changes
  only in `clear()`). The facts the engine kept in three arrays beside the slots (style class, font-size keyword, "the cascade read
  custom properties") are in the entry. `refs` counts elements; pseudo-element styles are never shared. A slot whose `refs` fall to 0
  is **parked, not freed**: retained boxes hold its address until layout has re-pointed them, so `StyleResult::end_frame()` (called
  at the end of `HtmlView::_update()`) frees what was parked. Destroyed elements (`Dom::take_released_styles()`) and `display: none`
  subtrees let go of their slots now; they were leaked until a full restyle.
- **Finding what is equal is what `shared_styles` already did** (cascade signature x parent style class x root font size, and the
  fingerprint in front of it), so the style output cannot differ: `SharedStyle` now holds a donor slot id (`StylePool::is_donor_for()`
  checks the entry is still true), not a style. An element whose cascade finds a donor **takes that slot** (`refs++`): no 6 KB copy,
  and no field-by-field diff when it is already on it (an unchanged restyle used to copy, diff and write back a whole style). The
  first element of a class computes its style into a slot of its own (in place, when it owned a slot that nobody hands out) and the
  slot becomes the donor. Elements that cannot take a slot whole keep a private one and leave a donor copy for the siblings, as
  before: those with an `ElementAnim`, declared `transition` or `animation`, and the body (its overflow goes to the viewport).
  `StyleEngine::set_style_pooling_enabled(false)` gives every element its own slot again (the sharing tests compare pooled against
  unpooled styles, with random pages and edits).
- **Donors are never written; copy on write is `StyleResult::writable(dom, node)`.** It returns the element's slot to write in place
  when it is the element's alone and not a donor (the address the boxes hold stays good, so hover on a unique element, the
  animation tick and the custom property fast path cost what they did); otherwise it copies the slot, moves the element to the copy
  and logs the move. Every in-place write in the engine goes through it, including the animation tick (`anim_update_element()` and
  task 399's `anim_update_in_place()`): **a new in-place writer must call `writable()` once, then write**, and set
  `styles.klass(slot)` to a new class if the style is no longer what its cascade alone gives.
- **Boxes follow an element to its new slot.** `Box::style` is the style's address and a paint-only change keeps the boxes. Each
  move is a `StyleMove{node, old address}` in `StyleResult::moves`; `LayoutTree::sync_styles()` (called by `HtmlView::_update()` right
  after the style stage, so every reader of boxes after it, the text effects and the form controls included, sees the new style;
  again first in `LayoutEngine::layout()` and `layout_incremental()`, before `build_display_list()`, and before `end_frame()` for the
  main and the measure tree; a full layout, which makes every box from the styles as they are, sets the tree's cursor to the end of
  the log) replays the log from the tree's own cursor and re-points `Box::style`, `pstyle` and the layout cache keys of the
  element's boxes: those under its principal box (not into the boxes of other elements, which may be on the same slot), its text
  children's, those of a `display: contents` element (no box: its text children), and, in a tree with inlines split around blocks,
  every box of the element. The old address is only compared, never read. A tree that missed moves (the log is dropped at 65,536
  entries) lays out in full.
- **Cost.** Reads are what they were (`Box::style` is the same pointer; `StyleResult::get()` is one more load). An element that
  moves costs one log entry and a walk over its own boxes; one that does not move costs nothing more. The sharing table can keep
  donors no element is on (like the copies it kept before): at most 4,096, let go of together.
- **Why whole styles and not groups.** Splitting `ComputedStyle` into inherited text, box, visual and rare groups, shared per group,
  would also share between classes that differ in one group. But the 344 fields are read at over a thousand sites that would become
  `style->group().field` (a mechanical rewrite the compiler cannot check for a field in the wrong group), every hot read gets a second
  hop, and whole-style sharing already catches what repeats on the pages that matter (rows, slots, buttons, menu items: `list` 20,007
  elements on 17 styles). `motion_box` is the same trick for one rare group (a `Ref` that is null when initial). Groups remain an
  option if counting shows unique but alike styles dominating.
- **Not shared, so what is left:** elements with an inline `style` attribute or `lang` (the sharing key cannot hold them), with an
  animation entry or declared transitions/animations, the body, and any element in a page with container queries or `cq` units.
  `ElementAnim::base` is still a whole copy per animated element.
- **Numbers** (`HtmlView.get_update_stats()`: `style_instances`, `style_unique`, `style_bytes`; `static` is the benchmark's memory row,
  `MEMORY_STATIC` delta): main menu 30 elements, 43 styles held on 30 unique slots (264 KB) to 17 held (105 KB), static 745 to 530 KiB;
  HUD 47 elements 64 to 40 held (394 to 246 KB), 1,098 to 870 KiB; inventory 1,525 to 522 held, 18,428 to 11,868 KiB; list 20,023 to 18
  held (123 MB to 111 KB of styles), 222,489 to 71,659 KiB; settings 199 to 85 held, 2,400 to 1,447 KiB; tooltips 609 to 7 held,
  7,392 to 3,141 KiB; transitions 69 to 66 held, 1,395 to 1,218 KiB.
- **Tests:** `[HtmlUI][StylePool]` (`tests/test_html_ui_style_pool.h`): siblings share one slot (with the unpooled control), a
  change moves only its element and the boxes follow it (`stale_boxes()` compares every box's style pointer with its element's),
  an animation on one row leaves the others alone, slots are let go of, and boxes follow `display: contents` and split inlines.
  `[HtmlUI][StyleSharing]`, `[Cascade]` and `[Has]` compare pooled with unpooled styles over random pages and edits.

### Changed-only display list and chunk-aware painter (task 203, wave 3, W-A, task 397)

Stages 2 and 3 of the Control study model (L1): both `build_display_list()` and `CanvasPainter::replay()` now do work proportional
to what changed rather than walking the whole page.

- **Layout damage and paint-self dirty bits (step a).** `LayoutTree::damage` (`LayoutDamage`: `full`, `document_scroll_changed`,
  `subtree_boxes`, `self_boxes`, capped at 256 entries per list before promoting to `full`) records which boxes were rebuilt,
  resized, moved or had their scroll state updated during `LayoutEngine::layout_incremental()`, sticky adjustments,
  `apply_scroll_offsets()` and `HtmlView::_mark_scrolled_box()`. `Node::dirty_paint_self` separates elements whose own paint style
  changed from ancestor `DIRTY_PAINT` bubbles so paint-only edits do not invalidate ancestor boxes. `StyleResult::may_have_blend`
  lets `find_isolated_contexts()` short-circuit when no box uses `mix-blend-mode`. `LayoutTree::damage_tracking = false` disables
  recording for tests.
- **Text effects, find, selection and blend in the incremental pass (task 622).** `HtmlView::paint_soft` asks for a display list build
  without dropping the paint cache (`paint_forced` drops it). The builder keeps in `PaintCache::prev_fx_sig` a signature per text box of what
  the typewriter, the text effects, find and the touch selection show in it (`compute_fx_state()`: a settled effect, a finished typewriter
  and a time that moves nothing do not change it; a script effect always does), and in `prev_isolated` the boxes `find_isolated_contexts()`
  isolated. `try_incremental_build()` paints again the owning chunk of each box whose signature or isolation differs (steps 4b and 4c)
  and nothing else for these. Text boxes a text effect moves are not plain for culling (`fx_nonplain`, `CullCache::fx_hash`).
- **A live canvas, a script uniform and the pointer under a shader repaint what changed (task 711).** `MediaHost::update_canvas()` writes
  the pixels into the texture the op already draws and asks for no build (a canvas is a `dynamic_marks` item, so a static plane that holds it
  is rendered every frame); a different size is still `paint_forced`. `HtmlElement::set_shader_parameter()` marks the node `DIRTY_PAINT`
  (the boxes of the node, its pseudo-element boxes and `extra_node_chunks` are painted again by step 2 of `try_incremental_build()`).
  A mouse move or leave while `DisplayList::uses_pointer` sets `paint_soft`, and the builder no longer refuses when the pointer moved:
  step 4d paints again the chunks with `uses_pointer` (`PaintCache::pointer_chunks_changed`). A page with `has_shader_pictures` (a shader
  as mask or border image) still builds in full. In the painter, a slow replay that finds the page as it was now binds the new buckets to
  the kept nodes (`_bind_kept()`) and keeps the chunk maps valid, so the next change takes the fast path (PNT-25).
- **A scroll, a slide, a scale and a fade keep the chunks below them (task 712).** A chunk was kept only for the exact `ChunkEnv` it was built
  in (a leaf also across a translation), so a layer above it that changed re-recorded everything below. `can_reuse_chunk()` now asks what the
  chunk and the chunks below it read. Each `DisplayChunk` says what its own ops read (`reads_alpha`: a push-layer's `ancestor_alpha` or a
  viewport's opacity; `reads_linear_exact`: a projected layer's resolution scale; `vis_inner`: a clip or layer that changes the visible
  rectangle below it) and `finish_sub_flags()` / `propagate_child_flags_to_parent()` join them with the chunks below it into `sub_reads_alpha`,
  `sub_reads_linear_exact`, `sub_vis_unsafe` (pointer shaders, shader images tested for visibility, `content-visibility: auto`, a culled
  box), `sub_vis_altered` (a clip or layer between a chunk's visible rectangle and a chunk below it: `vis_link_altered`) and `sub_cull_bounds`.
  A chunk is kept for another environment when the group and viewport depths, the parent type, the blend isolation and the validity of the
  visible rectangle are the same; the matrix has the same class (`linear_class_same()`: the same matrix when text is bitmap, otherwise the
  same `raster_factor_of()`) and nothing below reads it exactly; the inherited opacity is the same or nothing below holds it; and, where the
  translation or the visible rectangle moved, nothing below is visible-sensitive and what is culled below stays inside the new visible
  rectangle (`sub_cull_bounds`, only where no clip or layer lies between). A kept chunk with chunks below it is not visited, so their `env` is
  older: `env_moved_serial` on it and `env_serial` on them say so (`chunk_env_stale()`), and `promote_stale_dirty()` builds a dirty chunk from the
  nearest chunk above it with an environment it knows (a dirty chunk below a chunk that would be kept is also a reason not to keep it:
  `dirty_ancestors`). A stale chunk that is still asked to be built alone (a follow-up round) aborts the incremental build, which then
  records the whole list. `PaintCache::test_exact_env_only` gives the old rule for tests, `PaintCache::env_reused` counts the chunks kept
  for another environment. Not done: a scroller still builds its own chunk for each step (an unculled walk of its rows and two passes over
  them, DL-6), and an element that moved but has chunks below it is built again (its own ops only, DL-7).
- **The scans of an element's subtree are kept with its chunk, and a collect does not walk the clips that cannot give it a box (task 712, DL-11 and
  DL-17).** `scan_opacity()` (does a fade need a group), `ink_rect()` (how far a filter, mask or viewport reaches) and `subtree_has_backdrop()` (a rounded
  clip) walked the boxes below an element again whenever its chunk was built, every frame of its own opacity animation among them. Each now splits the
  question into the box's own part (worked out each time: its own fill, border, shadows, clip) and the part of the boxes below it, which is kept in
  `DisplayChunk::scan` (`SubtreeScan`: the rectangles of the opacity scan, the union of the ink, the backdrop answer). `scan_kept()` hands it out
  only for the box of the chunk being built, never for a box with a perspective, and drops it when the box's `visibility` changed (the text below
  inherits it). What cannot be kept is not: a filter below it (the shadow plan reads the layers around the box), a transform, a perspective or a
  plane of a 3D context below it (for the ink). It is dropped where the incremental pass learns of a change: `drop_scans_above()` for every box of
  the layout damage and for the boxes above a node with a paint change (its own box keeps it, unless a pseudo-element of it is below, `own_dirty_ok`),
  and for the whole subtree of a box laid out again; a full build makes the chunks new. `PaintCache::test_no_scan_cache` is the old way,
  `test_check_scans` works every kept answer out again and counts the differences (`scan_mismatches`, which must stay 0), `test_no_scan_drop` keeps
  stale answers to show that the check sees them, and `subtree_scans`, `scan_hits` and `scan_box_visits` count the walks, the answers kept and the
  boxes looked at. DL-17: `_collect_rec()` goes into a clip only where a fixed or absolutely positioned box could be taken by an owner above it
  (`clip_region_escapes()`, one walk of each clip's region a build, none on a page whose styles have no absolute or fixed box,
  `StyleResult::may_have_abspos`); inside a clip every other positioned box and stacking context is claimed by the clip (`clip_claims()`), so a
  box nested in d clips is no longer visited d + 1 times (`PaintCache::test_old_collect`, `collect_visits`).
- **A paint change to a row of a plain block list and a scroll step are set in place (task 713, DL-5 and DL-6).** A chunk that records at least
  `patch_min_ops` (24) ops keeps `ChunkPatchData` (`display_list.h`): the op range each box it walks itself wrote per phase (`BoxOpsRange`:
  own, text, decoration, first line, and whether an outline followed), the builder state before its scroll layer (`ChunkInner`), the index of
  its scroll op and the range of its scrollbars. `try_incremental_build()` sends a changed box (damage `self_boxes` or a DOM paint-dirty node)
  to `note_box_changed()` and a scrolled box to `note_scroll_changed()` and, where the chunk can be patched (`patch_chunk_usable()`: mounted,
  environment known, nothing that is culled, 3D, fixed, escaped, backdrop or `sensitive_to_*`), `evaluate_patches()` writes the box and what
  is under it (to the next chunk) again into a scratch chunk with the state restored from `ChunkInner`; it is accepted only when every range
  has the same number of ops, no outline appeared, the scratch has no side tables and its flags are within the chunk's. `commit_patches()`
  then overwrites the ops in place (and the scroll op's transform and the scrollbars for a scroll), after which the chunk counts as changed
  for the painter, which is unchanged. A scroller with chunks below it gets `env_moved_serial`, so a later edit in a child builds it once.
  `PaintCache::test_no_patch` gives the old rule for tests. Not done: a text edit (the text box is made new), culled pages, DL-6's
  z-list reuse and cull-by-position, PNT-10 (`canvas_painter.cpp`).
- **A display item is 232 bytes, and a small chunk is two heap blocks (task 714, DL-4 and DL-9).** `PaintOp` was 360 bytes of every field of every
  kind. The fields few kinds use are `PaintOpExt` (`display_list.h`, 128 bytes), owned by `PaintOp::ext` and made only for an op that needs it: a
  layer's (`opacity`, `transform`, `filter_index`, `ancestor_alpha`, `viewport_index`, `mask_index`), a clip's `polygon_index`, a stroked, moved or
  glyph-effect text's (`stroke_width`, `stroke_color`, `text_shift`, `glyph_from`, `glyph_to`, `fx_begin`, `fx_count`) and a box-shadow's `shadow`.
  `op.x()` reads them (the defaults when the op has none) and `op.xw()` makes them for a write; a copy of an op copies its ext, and the painter's
  hash reads the same values, so it covers them. A plain box, text or image op has no ext. A chunk keeps its first item in the chunk
  (`InlineVec<ChunkItem, 1>`), reserves room for two ops when it is made, and the `ChunkPatchData` every chunk is given while it is built (task
  713) is taken from and returned to a small per thread pool when the chunk is too small to keep it. Not done: an exact-size `ops` array (a
  chunk grows by half, so a big one holds about a third more room than ops), per-kind records instead of one struct (the other 232 bytes), a
  repeated background as one op, `DisplayList::ops` (the flat copy) kept after it is asked for.
- **Chunked retained display list (step b).** `DisplayList` keeps a retained tree of `DisplayChunk` entries indexed by `BoxId`
  (`chunks[0]` is the document root wrapper; each chunk owns its `PaintOp` list, optional `ChunkTables` side tables, interleaved
  `ChunkItem` (`OPS` and `CHILD`) sequence, `ChunkEnv` snapshot, structural flags and `build_serial`). `DisplayList::ensure_flat()`
  materialises the flat `ops` array lazily only when a caller asks for it (`get_display_list()`, inspector paint flashing or
  `CanvasPainter::set_chunk_replay(false)`). `build_display_list()` (`paint/display_list_builder.cpp`) collects dirty chunks in
  O(changed) from `LayoutTree::damage`, `Node::dirty_paint_self`, `scrolled_boxes` and focus changes, propagates stacking-context,
  clip, 3D-context, escaped-descendant, outline and ancestor-sensitivity (`sensitive_to_desc_geometry`, `sensitive_to_desc_backdrop`)
  transitions, and rebuilds only the affected chunks top-down. `prepare_cull()` skips descending into `content-visibility` skipped
  subtrees, and offscreen `content-visibility: auto` boxes allocate no chunk and emit no ops. Scroll and scrollbar changes use
  targeted `HtmlView::_mark_scrolled_box()` invalidation instead of forcing a full display list rebuild. `PaintCache::enabled = false`
  forces a from-scratch build for comparison tests.
- **Chunk-aware painter (step c).** `CanvasPainter::replay()` reads retained chunks directly through `ChunkOpRef` and per-chunk
  `ChunkTables` without calling `ensure_flat()` (the flat path is kept for `track_repaints` paint flashing and
  `set_chunk_replay(false)`). `_build_specs_chunks()` groups consecutive plain single-slice chunks (up to `BUCKET_MAX_CHUNKS = 8`
  slices or `BUCKET_MAX_OPS = 32` ops) and self-contained single-layer leaf chunks (`[PUSH_LAYER, plain ops..., POP_LAYER]`, such as
  faded inventory slots or small 3D viewports) into deterministic `ChunkBucket`s mapped 1-to-1 by `chunk_to_bucket[BoxId]`, and
  stores an own-ops hash for non-bucket container chunks in `non_bucket_chunk_hash`. On incremental frames with
  `structure_changed == false`, `_try_replay_changed_chunks()` visits only `DisplayList::changed_chunks`: container chunks whose
  own ops did not change are verified by hash in O(1), and touched buckets are re-hashed and either rewritten in place
  (`_rewrite_rows()`, zero canvas items recorded) or re-recorded into their recycled canvas item (`_recycle_run()`), after which
  `_invalidate_ancestors_and_viewports()` clears ancestor `content` hashes and triggers `VIEWPORT_UPDATE_ONCE` on any enclosing static
  `Node::VIEWPORT`. Replaying an unchanged `DisplayList` returns in O(1) via `build_serial`. Structural transitions, shader or batch
  kind changes, hoisted-interior transitions, geometry edits inside a rounded clip (`inside_rounded_clip`) or ops-texture growth
  (`alloc_failed`) fall back cleanly to `_build_specs_chunks()` and `_reconcile()`.
- **What stays on the fast path (task 203, 2026-12-20).** Three things that used to send a frame to the slow path no longer do. A group
  `_reconcile()` keeps whole binds the buckets and clips inside it (`_bind_kept()`), so the next change inside an opacity or clip group
  finds its canvas item. A wrapped layer's opacity and transform are not part of its hash: `_apply_layer()` sets them in place. One
  childless chunk that takes another's place in the same parent (a tooltip moving to the next item) is a `SwappedChunk`, handed over by
  `_swap_chunk()`, not a `structure_changed`. Tests: the two last `[ChunkPainter]` cases, which compare each step with a fresh replay.
- **Tests.** `[HtmlUI][Perf][Damage]` (step a); `[HtmlUI][Paint][Chunks]` (step b: field-for-field `DisplayList` equivalence and
  chunk/op counts against `PaintCache::enabled = false` across a 500-slot inventory grid, escaping tooltips, z-index transitions,
  `content-visibility` scrolling, 2D/3D transforms, clips, filters, opacity, fixed/sticky, collapsed tables and container scrolling);
  `[HtmlUI][Paint][ChunkPainter]` (step c: `recorded_digest`, `check_integrity`, unflattened `flat_dirty` check and work counting on
  the 500-slot inventory grid, `display: grid` slots with locked `opacity` items, rounded-clip `square_clips` transitions, 3D
  viewport inner edits, `content-visibility: auto` scrolling and ops-texture row growth).

## A script's small changes, written in place (task 203, 2026-12-19)

What a frame of a live page (bars, timers, sliders) changes is written over what is there, at every stage:

- **Style** (`StyleEngine::patch_inline()`): a plain number, px or percentage written to an inline `width`, `left`, `flex-grow`, `opacity`
  and the like goes into the element's computed style with no cascade. `Node::style_inline_only` says the writes are all that marked the
  element; any other mark takes it back. The cascade still runs when a rule could win (`!important`), when a selector reads the `style`
  attribute, and with transitions, animations, `inherit` on a property that does not inherit, or `attr()`.
- **Boxes** (`take_freed_ids()`): a rebuilt subtree of the same shape takes the box ids of the one it replaces, so what is kept by box id
  (display list chunks, painter buckets) stays valid.
- **Painter**: the facts of each op are kept per chunk version (`BucketSlice::facts`), and only the rows written are sent to the data
  texture (`RenderingServer::texture_2d_update_rows()`, C++ only), or all of it when that is more than half.
  A bucket holds up to 8 chunks, or 4 once the page only changes what its boxes show (`_choose_bucket_size()`): the bucket is recorded
  whole, so small ones make a change cheap, while a page that keeps gaining and losing boxes walks every bucket and wants few. A heat count
  per chunk was tried and dropped: a page whose changes move around (the inventory) made its buckets again for hundreds of frames.
  A box that clips what is inside it with a scissor (`ChunkClip`: its own draws, the clip, child chunks or draws of its own, the end of the
  clip) is changed in place too: its background and its contents are buckets, and the clip's item gets the new rectangle. A rounded clip is
  a scissor only while nothing inside reaches a corner, so `_update_chunk_clip()` runs `_find_square_clips()` on that box's ops each time
  and the page is reconciled when the clip needs its mask. A rounded clip inside another rounded one is always reconciled.

Tests: `test_html_ui_inline_values.h` (against a whole restyle and a layout from scratch) and `tests/live_pixels/run.sh` (a page changed for
120 frames against one made in its last state, pixel for pixel, Vulkan and OpenGL).

### A popup painted above its box moves with it (task 203)

A positioned box with a `z-index` inside a box that makes no stacking context is painted by a chunk above that box. When layout moves the box, `try_incremental_build()` marks such descendants for a rebuild as well: they are not reached from the box's own chunk, and their background stayed where it was while their text moved.

### Buckets taken over when the structure changes (task 203)

A list whose structure changed (a tooltip opened) is grouped again whole, but a bucket none of whose chunks changed is taken over with its keys (`BucketSlice::drawn`, `_old_bucket_at()`): `_track_ops()` and the feeding loop do not read its ops. Only where a new grouping would start a bucket at its first chunk and end it after its last, so the items stay those of a fresh replay. Not for wrapped layers, buckets in a rounded clip or after ink carried from a run before them. `Stats::buckets_reused` counts them.

### The paragraph cache frees a little at a time (task 203)

Shaped texts nobody holds are kept in the order they were let go of. Past the limit (2 MiB of estimated cost, or twice the most that were held) each release frees the two oldest, where it used to empty the whole cache: a HUD that shows new numbers every frame freed thousands of texts in one frame. `held_peak` goes down by the cost of each text freed, so the room a large page needed is given back.

The limit is a size, not a count (task 526). A shaped text keeps its HarfBuzz buffer, bidi and break data and glyph vectors in the text server, 2.9 KB for a counter of four digits, and the count it was first limited by (4,096) left 12 MB of them behind in Tuckr, whose money counter makes a new text every frame. `entry_cost()` estimates one as 1,536 bytes plus 128 per character (`shaped_text_get_range()`); `held`, `held_peak` and `available` are sums of it.

### Shaders and the style engine are made when needed (task 526)

`painter_full` is made by the first run that takes it (`CanvasPainter::_full_material()`), not by `is_available()`: it is six canvas variants of a big fragment program, about 11 MB of heap in the Vulkan driver (the SPIR-V of each stage is kept for specialisation, and the driver holds its own copy), and a page of plain boxes and text draws everything with `painter_simple`. `is_full_shader_made()` and `is_simple_shader_made()` tell the tests. `StyleEngine::Impl` made its two rarely used `CascadeResult`s (`rollback_cascade`, for `revert-layer`, and `starting_cascade`, for @starting-style) with every view, 17 KB each: they are made with the first use. `FontFile::load_dynamic_font()` hands a second load of the same path the bytes the first still holds (weak, by `ObjectID`, checked against the file's time and the bytes' address), so the SystemFont copies a page makes (weights, MSDF twins, the emoji copy) hold one copy of a system font file between them.

### An empty element's box is made new in place (task 203)

A change of a child's style rebuilds its box. For an element with nothing inside (a bar's fill, a slider's spacers) the box is only what the style says, so `FlowCtx::renew_empty_child()` resets the `Box` where it is, to what `build_element_box()` makes, and skips the tear-down, the append and `take_freed_ids()`. `LayoutTree::renewed_boxes` counts them. `box_establishes_bfc()` is shared by both, so they cannot disagree.

### A box that keeps changing beside text gets its own bucket (task 203)

A chunk bucket is one canvas item and is recorded whole, so a label that shared one with a slider was recorded on every move. `_note_lone_change()` counts the times a bucket is recorded again while text in another of its slices stood still; after `LONE_CHANGES_MIN` the changing chunks go into `lone_chunks` and the next replay groups again, with a bucket each for them (`_bucket_takes()`). At most `LONE_CHUNKS_MAX` of them, cleared by a full replay. `Stats::texts` counts the texts a replay recorded.

A chunk alone in its bucket can have the same trouble inside: a panel whose lines are plain paragraphs is one chunk, and one new line drew them all. When a text of such a chunk stood still through `LONE_CHANGES_MIN` changes, the chunk goes into `cut_chunks` and the next grouping gives it a bucket for each text (`PART_PIECE`, at most `PIECES_MAX`; what is drawn before the first text goes with it). `chunk_to_bucket` names the first piece, and a change of the chunk visits all of them: those whose ops hash the same record nothing. A change in the number of ops groups the page again.

### A slider a script moves is synced once (task 203)

`FormControls::set_value()` of a range writes the value and sets `parts_wanted`; the next `sync_parts()` places the thumb. It used to write the spacers and check the validity at once and then do both again in the update. No value makes a range invalid. `short_number()` writes the spacers' numbers without `String::num()`.

### One plain word is not searched for line breaks (task 203)

`is_single_plain_word()`: a paragraph that is one word of ASCII letters and digits, or a number (`1,234`, `12:34`, `50/100`, `75%`), has no opportunity to break, so `InlineBuilder::shape()` skips `shaped_text_update_breaks()`, which makes a break iterator for every new text. Not for text with a space: the space's mark is what word spacing is added to.

`is_plain_words()`: such words with single spaces between them (`Wave 12`, `Find 3/12 herbs`) break after each space and nowhere else, so `shape()` writes the opportunities itself. Word spacing, `text-align: justify` and ruby need the TextServer's marks on the spaces, and ask for them, also when the paragraph was another element's that did not. A test compares both rules with ICU on random strings in nine languages.

### A counter's digits are swapped, not shaped (task 203)

`FlowCtx::patch_text()` first asks `paragraph_cache_with_digits()`: when the new text differs from the old in ASCII digits only,
`TextServer::shaped_text_duplicate_with_digits()` copies the shaped text and replaces the glyph indices. A font qualifies when its ten digits
have one advance and shaping does nothing to them (`DIGITS_PLAIN`), or only kerns pairs (`DIGITS_KERNED`: every pair beside a changed digit is
checked and remembered; Arimo kerns "11"). Anything else returns an empty RID and is shaped as before. Left-to-right horizontal text only.

### A bar's width is written in place (task 203)

A script's `width` alone marks `Node::layout_width_only`; `patch_width()` (`layout_engine.cpp`) then sets the box's width and settles the overflow
above it, with nothing rebuilt or laid out. It declines unless nothing can tell: the box is a block or stands alone as a positioned box, its parent's
width ignores its content (`width_ignores_content()`), and what is in it ignores the width (`content_ignores_width()`). The table in
`test_html_ui_inline_values.h` lists the pages that may and may not take this path.

### A click hit-tests once (task 203)

`HtmlView::_hit_box()` keeps its answer until a frame, an update, a scroll or a change of content: queueing an update does not move the page, and `:active` is
not content. The links, flags and `hit_ink` of `Box` are in its first 64 bytes, as that is what a walk over siblings reads.

## Chrome DevTools on the UI main screen (task 406, stages 1 to 4, and the tasks 431 to 435)

Chrome's own DevTools can attach to the page open on the **UI** main screen and show its Elements tree, with the selection, the
highlight and the pick tool shared with the screen. Stage 1 reads the DOM and shares selection; stage 2 is the CSS domain (Styles and
Computed read, and edited there); stage 3 edits the DOM from the Elements panel; stage 4 is the Layout pane's grid and flex overlays and
emulation (the preview's size and preferences); the console (task 435) lists what went wrong in the page and, as a game will use it, in the handlers of its events. A running game is "Chrome DevTools on a running game" below; an exported game has this code only when it is a debug export that asked for it ("DevTools on a device" below), or a release export that was specifically enabled ("DevTools on a release export"). The code is `editor/cdp/`; nothing in it runs unless the editor setting is on.

Settings (`EditorSettings`): `network/html_ui_devtools/enable` (default `false`; no socket is opened and nothing is polled while it
is off) and `network/html_ui_devtools/port` (default 9333). Opening it: `chrome://inspect` > Configure... > `localhost:9333`, then
"inspect" on the page; or `devtools://devtools/bundled/inspector.html?ws=127.0.0.1:9333/devtools/page/<id>` (the id is in `/json/list`).

Files, one per piece so a stage adds a domain with one file and one line in `CdpServer::_build_methods()`:
- `cdp_server.{h,cpp}`: the listener (`TCPServer` on 127.0.0.1 only), HTTP discovery (`/json/version`, `/json`, `/json/list`,
  `/json/activate/<id>`) and its own WebSocket framing for `/devtools/page/<id>`. It does not use `WebSocketPeer`: that reads the
  upgrade request off the socket itself, with no place to refuse a Host or Origin before it accepts, and the endpoint needs no
  `modules/websocket` (so there is nothing to guard for builds without it).
- `cdp_session.{h,cpp}`: one client's messages: JSON parse, the command table, replies and the events of the domains it enabled.
- `cdp_protocol.h`, `cdp_page.h`, `cdp_domains.h`: the shared types, the page interface the domains see, the registration functions.
- `cdp_browser.cpp` (Browser, Target, Page, Runtime, Inspector, Log, Network, Debugger and the "enable" commands the frontend sends
  at start; `Runtime.evaluate` answers that the preview runs no expressions), `cdp_dom.cpp` (DOM read), `cdp_overlay.cpp` (highlight, pick
  mode), `cdp_css.cpp` (the CSS domain, below) with `cdp_css_model.{h,cpp}` (the pure parts: line/column index, range and text checks,
  the CSSStyle builders) and `html_ui_cdp_css.cpp` (the screen's half of the CSS interface), `cdp_dom_edit.cpp` (the DOM editing
  commands, below) with `html_ui_cdp_dom.cpp` (the screen's half: the source patches and the undo mapping) and
  `cdp_tree_diff.{h,cpp}` (what stays the same between two readings of the page).
- `html_ui_cdp.{h,cpp}`: `HtmlUICdp`, the screen's end: the page (`CdpPage`), the settings, the bookkeeping of what was told to
  whom. `HtmlUIEditor` calls `document_reloaded()` (every `_reload_preview()`), `selection_changed()` (end of `_select_node()`),
  `pick_toggled()` and `poll()` (from `NOTIFICATION_PROCESS`, which is on only while listening).

Node ids. The preview's `Dom` is read again for every change, so its `NodeId` is not a protocol id: `HtmlUICdp` holds a protocol id
for every node a client was shown (`node_to_id`/`id_to_node`, a counter that only goes up, so an id is never given to another node, and
an id of a node that is gone is simply unknown). Every reload of the preview is compared with the tree the sessions were last told
(`NodeSnapshot`: per node alive, type, tag, parent, next sibling, text, attributes) by `CdpTreeDiff`: when the shape is the same the
ids carry over and only what differs is sent (`DOM.attributeModified`, `attributeRemoved`, `characterDataModified`); when children were
added, removed or moved it matches the same children at both ends of a child list (compared deeply, field by field, so a hash collision
cannot pair two nodes that differ) and the longest run of the same elements in the middle (name and `id` first, then the same name), and
sends `DOM.childNodeRemoved`, `childNodeInserted` (with the whole new subtree and `previousNodeId`) and `childNodeCountUpdated` for the
parents a session has the children of; the frontend keeps its expanded tree and its selection through an edit. The diff checks its own
result (a matched node has a matched parent, order is kept); when it is not sure, or the page is too different, it falls back to what
stage 1 did: the document's epoch moves on, all ids are forgotten and `DOM.documentUpdated` is sent. Right beats fine-grained. The editor marks every element of the preview with `data-hu-n="<index in
the source tree>"` (`_reload_preview()`); DevTools never sees that attribute, and `HtmlUICdp` uses it to map a DOM node to the
source element the screen selects (`_select_node`, which also shows its start tag in the Source view and its rule in the Styles pane).
`DOM.getOuterHTML` returns the element's text as written in the source (its span), so DevTools shows the file, not the preview's
serialisation. Elements the parser made (`<head>`, `<body>`) have no source and are serialised from the DOM.

Selection and highlight. DevTools' `DOM.setInspectedNode` calls `_select_node()`; a selection made on the screen (a click in the
preview, the tree, the caret) sends `Overlay.inspectNodeRequested` with the node, which the frontend reveals in Elements; a
selection DevTools made is not sent back to it. `Overlay.highlightNode`/`hideHighlight` are the preview's own hover overlay
(`_show_hover`), `Overlay.setInspectMode searchForNode` is the pick button (the next click selects, as it does for the screen, and
reports `inspectNodeRequested`; Esc reports `Overlay.inspectModeCanceled`). The last client leaving ends pick mode and the highlight.

Security (any website the user visits can try `ws://127.0.0.1:<port>`):
- The Host header must be `127.0.0.1` or `localhost` with this listener's port (DNS rebinding); two Host headers, a missing one,
  a missing port, an IPv6 literal and look-alike names are refused (403).
- A request with an Origin must have `devtools://devtools` or the listener's own origin; every other value, `null` included, is 403,
  for the JSON endpoints as well as the upgrade. A request with none (a tool, not a web page) is served.
- The target id is 128 random bits, new at every start of the listener; no response carries an `Access-Control-*` header.
- Bounds: 8 connections (more are closed), 4 sessions (503), 8 KiB of request line and headers (431), 64 headers, no body, a request
  that is not complete in 5 s (408), 1 MiB per WebSocket message (close 1009, refused on the frame header, before the payload is read),
  32 MiB of unread output or 10 s of no progress writing to a client (dropped), 32 frames handled per client per frame, JSON nested
  past 32 levels refused before it is parsed, ten messages in a row that are not CDP close the connection (1008).
- WebSocket framing is strict: client frames must be masked, no reserved bits or opcodes, control frames at most 125 bytes and
  not fragmented, text must be UTF-8, binary is refused (1003); an upgrade key that is not 16 bytes of base64 is 400.

The browser endpoint (task 744). `/json/version` carries `webSocketDebuggerUrl`, `ws://127.0.0.1:<port>/devtools/browser/<id>` (128 random
bits like the target id, the same Host and Origin rules, at most 2 such connections), which a tool that attaches to a browser rather than to
one page connects to (`chrome-devtools-mcp --browserUrl`, Puppeteer's `connect()`). It answers `Browser.getVersion`, `Target.getTargets`,
`getTargetInfo`, `setDiscoverTargets` (`targetCreated`, `targetInfoChanged`, `targetDestroyed` as the title or url changes or a game's
page comes and goes), `setAutoAttach`, `attachToTarget` and `detachFromTarget` (flattened sessions only), and says no to `createTarget`,
`createBrowserContext` and `Browser.close`. A message with a `sessionId` goes to that session: the UI screen's page gets a `CdpSession` as
the per-page endpoint makes, a game's page is relayed as the per-page endpoint relays it; what it sends goes out tagged with the id. A
session is a `Connection` with no socket (`parent`, `session_id`), so the page's per-client state (emulation, the pointer, the
screencast) keys on it as on any client, and the sessions end with the browser connection. Unknown methods are CDP errors. A page has
no JavaScript: `Runtime.evaluate` and `callFunctionOn` answer that as an error (so an MCP `evaluate_script` fails clearly).
Code: `editor/cdp/cdp_browser_endpoint.cpp`.

Test: `modules/html_ui/tests/cdp_devtools/run.sh` (a raw CDP client in Node against a windowed editor under Xvfb).

### The CSS domain (stage 2)

Everything the Styles and Computed panes call, with the editor's own data and its own edit path. `CSS.enable` sends
`styleSheetAdded` for every sheet (the linked files, each `<style>` element of the page, the user agent sheet with
`origin: "user-agent"`), and then `styleSheetChanged`, `styleSheetRemoved` and `styleSheetAdded` as the files change or the page
reloads: `CdpCssState::sync()` (called from `document_reloaded()`) compares the sheets and their texts with what each session was
told. Reading: `getStyleSheetText`, `getMatchedStylesForNode` (inline style, matched rules weakest first with the user agent's before
the page's, one `inherited` entry per ancestor element nearest first, `matchingSelectors` for a list), `getInlineStylesForNode`,
`getComputedStyleForNode`, and answers (empty or `[]`) for what the frontend asks at start (`getMediaQueries`, `getLayersForNode`,
`getPlatformFontsForNode`, `trackComputedStyleUpdates`, `getAnimatedStylesForNode`, ...). Animation styles and pseudo-element
rules are empty (`pseudoElements` is always `[]`; `HtmlView` does not expose a pseudo-element's matches). Methods the frontend
sends that are not registered are counted in `CdpServer::unknown_methods` (shown by `get_state()` and logged with `--verbose`):
read that list to decide what a later stage needs.

Sheets and ids. A sheet is keyed by `file:<path>`, `style:<page>:<n>` (the nth `<style>` element) or `ua`; `CdpCssState::get_id()`
gives each key a protocol id (a decimal string) that stays the same while the sheet exists and when it comes back, so DevTools keeps
its edits' targets through a reload. The element's inline style has the id `inline:<nodeId>` and is not announced as a sheet. The
sheet text is the file's (as the editor holds it: unsaved buffer, built-in resource or disk, `HtmlUIStyleFiles::TextSource`); a
`<style>` sheet's text is that element's content, and its header carries `startLine`/`startColumn` where the content begins in the
page. Ranges are 0-based lines and UTF-16 columns relative to the sheet text (`CdpTextIndex`; a lone `\r`, `\r\n`, `\n` and `\f`
end a line), each property has its own `range` and `text`, and a declaration the Styles pane switched off (`/* name: value; */`) is a
property with `disabled: true` and the comment as its range.

Edits. `setStyleTexts` (a value, a name, a declaration added, deleted or switched off or on: the client sends the style's whole new
text), `setRuleSelector`, `addRule` and `setStyleSheetText` are text patches on the file through
`HtmlUICdp::apply_file_edits()`, which hands them to `HtmlUIEditor::_commit_files_text()`: one step of the editor's undo, the Source
view, the Styles pane and the preview follow, and an inline style is a patch of the `style` attribute (`HtmlSourcePatcher`). Nothing
writes a file or re-serialises one. A style text from DevTools is patched in minimally (what both texts share at the ends is left
alone) and keeps the whitespace the block had when the client's text has none (DevTools writes `a {color: red;}`). The originating
connection is not sent `styleSheetChanged` for its own edit (`edit_origin`), the others are; an edit made in the editor reaches
every connection the same way. Ranges and text from a client are untrusted, and all of these are refused with protocol error -32000
(or -32602 for a malformed parameter) and no change:
- a style range must be exactly the content range of a style block of the sheet as it is now (stale, shifted, out of bounds, inside a
  surrogate pair, the whole rule, the whole sheet), a selector range exactly the selector of a rule;
- the user agent sheet (no id of an editable sheet) and an unknown or stale id (an element that has left the page included);
- a style text must be balanced (closed comments, strings, parentheses and braces, no NUL) so it cannot end its block and inject a
  rule; a selector has no `{ } ;` and must parse; `addRule` takes exactly one style rule, not inside another rule; a `<style>`
  text cannot contain `</style`;
- sizes: 256K characters for a style text, 512K for a sheet, 4096 for a selector, 64 edits per call, two edits of one style;
- `setMediaText`, `setContainerQueryText`, `setSupportsText`, `setScopeText`, `setKeyframeKey`, `setNavigationText`: "cannot be
  edited here" (the editor has no write-back for them).

Known gaps: forced pseudo-states (`forcePseudoState`) reach the page but not the Styles pane's toggles; no shorthand expansion
(`shorthandEntries`); `setEffectivePropertyValueForNode` is not built.

A style edit is also refused when its text would join badly with the file around it (`cdp_edit_joins_badly()`): new text that ends in a
lone backslash, in an escape that swallows the next structural character, or in `/` before a `*` that follows; text that starts with
`*` after a `/`; and a `</style` in the sheet of a `<style>` element. A style text may not end in an unpaired backslash, inside a string
or outside one, nor have one before a line break.

### DOM editing (stage 3)

`DOM.setAttributeValue`, `setAttributesAsText` (add, change, rename in place, remove, several at once; the text is read as the
attributes of a `<div>`), `removeAttribute`, `setNodeValue` (text and comments), `setNodeName`, `setOuterHTML` ("Edit as HTML"),
`removeNode`, `moveTo` (drag and drop in the tree), `copyTo`, and `undo`, `redo` and `markUndoableState`. Each is a text patch on the
page's source built by `HtmlSourcePatcher` (the same functions the screen's own tools use: the quote style of an attribute is kept
and a value is escaped for it, text is escaped as text, a moved element keeps its text) and applied through `_apply_edits()` ->
`HtmlUIEditor::_commit_files_text()`: **one undo step per command**, and the Source view, the Styles pane, the preview and the
selection follow. Nothing re-serialises or writes a file. A command answers once the page is changed (rename, move and copy answer the
`nodeId` of the element at its new place), and DevTools is told by the same diff as for any change made in the editor, so an edit made
in the Source view, the designer or by undo reaches DevTools the same way a DevTools edit does.

The source an element has: an element is the source element whose `data-hu-n` it carries, a text or comment node is the source
text/comment that begins and ends where it does (the preview's spans are converted from the marked text back to the source's). A node
with no place in the source (made by the parser: an implied `<tbody>`; by a component; by a script) cannot be edited. Edits are made
only while the preview is the text the editor has (the screen's source and the one the preview was read from are the same), or they are
refused with "try again".

Refused with a protocol error and no change: a node that is unknown, stale, the document or not in the source; `<html>`, `<head>` and
`<body>` removed, moved, copied, renamed or replaced by something else (their attributes and children may change; `setOuterHTML` on one
takes exactly one element of the same name); moving an element into itself or what is inside it, or before a node that is not a child
of the target; putting anything inside a void element, `<script>`, `<style>`, `<textarea>`, `<title>` or `<template>`; a new tag name
that is not a plain name, is a void or raw-text element, a table, `html`/`head`/`body`/`svg`/`math`/`template` and so on, or the
rename of any of those; an attribute name with a space, quote, `<>/=` or a control character, or the editor's own `data-hu-n`; text that
would end a comment (`-->`, `--!>`, a start with `>` or `->`) or a `<script>`/`<style>` (`</script`, `</style`); markup for
`setOuterHTML` that is not whole (an element with no end tag that is not void, a stray end tag, a doctype, an unclosed comment, tag or
quote, a `<body>` in the page, frames, the editor's mark); a NUL in any message of a command (Godot's JSON reader would write
U+FFFD). Sizes: 256 characters for an attribute name, 256K for a value, 64K and 256 attributes for an attributes text, 512K for text
or markup, 64 for a tag name. Edits that change nothing (the same value, a move to where the element is, removing an attribute that
is not there) are answered and are no undo step.

Selection after an edit. A change to the page's text that does not come from the Source view leaves the Source view's caret in the new
text, and the screen selects the element under the caret a moment later (`_sync_from_caret`): DevTools saw its selection jump to the
`<body>` after "+" added a rule to a `<style>` element. A DevTools edit (and `DOM.undo`/`redo`) therefore puts the caret on the start
tag of the selected element afterwards (`_keep_caret_on_selection()`). An edit that makes an element (rename, `setOuterHTML`, `moveTo`,
`copyTo`) selects that element. A rule added at the end of a sheet is set apart by one blank line, counting the line breaks the client's
rule text has of its own (the frontend's starts with two).

Undo. `DOM.undo`/`redo` run the editor's own undo, but only for the change DevTools made. `HtmlUICdp` notes each DevTools commit (its
history, the action's timestamp and name, the sizes of the history's two stacks and the `UndoRedo` version) and runs `undo_history()`
only when the top of that history is that action, unchanged. Anything the user did in the editor after it (a Styles pane edit, typing,
the editor's own undo) makes `DOM.undo` an error ("the editor's undo history has moved on") and drops the notes: it cannot undo an
unrelated edit. `DOM.markUndoableState` is accepted and does nothing (every command is its own step).

Test: `modules/html_ui/tests/cdp_devtools/run.sh` runs four parts at the same time, each with its own editor, scratch copy of the
project, port and XDG folders: `cdp_test.mjs` (listener, security, DOM, selection; `page.html`), `css_test.mjs` (the CSS domain: sheets
and events, matched/inline/computed with ranges checked against the text, each edit kind with the file text compared exactly, undo and
redo in the editor, edits from the editor, hostile input; `styled.html` and `styled.css`), `dom_test.mjs` (the editing commands with
the file text compared exactly, the events, undo and redo, the selection afterwards, hostile input, edits from the editor, two clients,
and a client that never reads; `dom.html`) and `overlay_test.mjs` (stage 4, below; `layout.html`). `cdp_client.mjs` is the shared raw client; the `cdp_test` editor plugin has commands for the
editor side (`set_file`, `source_replace`, `file_text`, `style_edit`, `styles`, `undo`, `redo`, `clear_history`, `screenshot`).

### Layout overlays and emulation (stage 4)

Two things the frontend's panes need that change what the preview shows: the Layout pane's grid and flex check boxes, and the Rendering
tab's emulation. Both are held per client by the page (`html_ui_cdp_emulation.cpp`), shown by the preview's own controls, and taken away
when the client lets go, leaves, or the page changes. Neither writes the page's file, the project, an undo step or an editor setting.

Grid and flex overlays. `Overlay.setShowGridOverlays` and `setShowFlexOverlays` (a list per call, replacing the client's last one; the
frontend sends the whole set of ticked containers each time) make the screen's own `HtmlUILayoutOverlay` draw those elements, the same
drawing the Layout pane's check boxes use: `HtmlUIEditor::_refresh_layout()` draws the pane's ticked containers and the clients', each
element once. The client's boxes are not the pane's: the pane's check boxes stay as the user left them. What the config says that the
overlay can draw is honoured: `showPositiveLineNumbers`/`showNegativeLineNumbers` and `showLineNames` (the overlay's three label modes),
`showTrackSizes`, `showAreaNames`, `showGridExtensionLines`, and the colour (`gridBorderColor`, else the row or column line colour; a
flex container's `containerBorder.color`). The rest (dash patterns, the gap and hatch colours, negative line numbers, the item and
distributed-space colours) is the overlay's own look. The overlay has one set of settings, so while any client has grids showing it
draws with the settings of the client that asked last, for every grid, the pane's included; the pane's boxes and the settings it saved
are not written, so the pane's own look is back when the client lets go. A list is refused whole (-32602, or -32000 for a node that does
not exist or is not an element) and nothing changes; at most 256 overlays; the same element twice is drawn once.

An overlay is kept by protocol id (stage 1's), so it follows its element through an edit and a reload: the ids carry over exactly as the
frontend's own open nodes do, `document_reloaded()` makes the overlays follow the new page and draws again, and an element that is gone
has no overlay (and a new element of the same text does not get it back). When the diff cannot match the old page to the new one the ids
are forgotten and so are the overlays; a client has to ask again. An element that is no longer a container of that kind (its
`display` changed) is not drawn, and is drawn again when it is one. `Overlay.disable`, the client leaving and the listener stopping take
a client's overlays away. `DOM.getNodesForSubtreeByStyle` (any of the listed computed styles, in document order, the nodes made known to
the client) is what the Layout pane calls to list the containers and badge them in the Elements panel.

Not drawn, so not accepted: `setShowScrollSnapOverlays`, `setShowContainerQueryOverlays`, `setShowIsolatedElements`, `setShowHinge` and
`setShowWindowControlsOverlay` answer an error for a non-empty request and accept an empty one. The browser's compositor overlays (paint
rects, frame rate, layout shifts and so on) are accepted and do nothing: there is no compositor to show.

`Overlay.highlightNode` is the preview's hover (stage 1) and now honours the part of `highlightConfig` the hover can draw: `showInfo` (the
name tag; absent means shown) and `contentColor`, `paddingColor`, `borderColor` and `marginColor` (`HtmlUIOverlay::HoverStyle`, which
a hover by the pointer resets). Grid and flex parts of the config are not drawn by it.

Emulation (`cdp_emulation.cpp`). `setDeviceMetricsOverride` is the preview's size: the stage and the view are that size, the toolbar's
width and height boxes show it and cannot be edited (and the device menu is off) while a client has it, and clearing puts back what the
user had set, not a default. The size must be a whole number from 64 to 8192 (the toolbar boxes' own range); 0, a negative, a huge, a
string, `null` or a missing value is -32602 and nothing changes. `deviceScaleFactor` (0, or 0.25 to 8) is the view's raster scale
(`HtmlView::set_raster_scale()`): `resolution` media queries, `image-set()` and SVG see it, and the preview is not drawn bigger.
`mobile: true`, a `scale` other than 1 and touch emulation are refused (-32000): the preview has no mobile viewport, page scale or touch
input (`setTouchEmulationEnabled` and `setEmitTouchEventsForMouse` accept `false`, `setFocusEmulationEnabled` and
`setAutoDarkModeOverride` too). Screen size, position and orientation are ignored. `setEmulatedMedia` sets the view's `color_scheme`
(`prefers-color-scheme` light or dark), `reduced_motion`, `contrast` (`more`, `less`, `no-preference`) and `forced_colors`; the list
replaces the client's last one, an empty value means not emulated, and the whole call is refused (-32000 for a value or feature the
preview has no setting for, -32602 for a malformed list) with nothing applied: `print` media, `prefers-reduced-data`,
`prefers-reduced-transparency` and `color-gamut` (accepted only with an empty value), `prefers-contrast: custom`, an unknown name.
`setEmulatedVisionDeficiency` takes `protanopia`, `deuteranopia`, `tritanopia` (the view's `color_vision`) and `none`; blurred vision,
reduced contrast and achromatopsia are refused. The view's preferences are set on the view itself, so what it had before (auto: the
project's and the display's answers) is what comes back.

Several clients. The preview has one value of each setting (colour scheme, motion, contrast, forced colours, vision, pixel ratio, size),
and the client that last *changed* it has it: asking again for the value a client already asked for is not a change, so a client that
repeats itself does not take a setting from one that changed it later. When that client clears the setting or leaves, the client
before it has it, and with none left the preview has what it had. Overlays are summed. All of it is put back when the client leaves
(`session_closed()` with the connection id), when the listener stops, and when the editor opens another page (`document_reloaded()`
sees the path differ); an edit of the same page keeps it.

The frontend. Chrome's frontend attached to a remote target (`inspector.html?ws=`, which is how this listener is opened) has no
responsive device toolbar: its toolbar button toggles a screencast pane (the picture pane, below) and `Ctrl+Shift+M` does nothing. What
it does work with is the Layout pane (the check boxes, the settings, the badges) and the Rendering tab: `prefers-color-scheme` and
`prefers-reduced-motion` (both checked in a real frontend; the other features and the vision deficiencies are the same commands, checked
by the raw client). Device sizes are
reachable from any CDP client that sends `Emulation.setDeviceMetricsOverride`.

The picture pane (task 472). Chrome's frontend shows the page as a picture, and a click in it goes to the page: `Page.startScreencast`,
`stopScreencast`, `screencastFrameAck`, the events `Page.screencastFrame` and `Page.screencastVisibilityChanged`, `Page.captureScreenshot`,
and `Input.dispatchMouseEvent`, `Input.emulateTouchFromMouseEvent`, `Input.dispatchKeyEvent` and `Input.insertText`. It is the same for the
editor's UI-screen preview and for a running game's `HtmlView` (`CdpViewPage` holds one `CdpScreencaster`; `cdp_screencast.cpp` and
`cdp_input.cpp`). Element picking in the picture is `DOM.getNodeForLocation`, which already existed.

The picture. It is the `HtmlView`'s own area of what its viewport drew, so it is the view and nothing around it, whether the view sits in a
`CanvasLayer`, in a `SubViewport` or under a scale: the area is `viewport->get_final_transform() * view->get_global_transform_with_canvas()`
applied to the view's rectangle, in the viewport texture's pixels. A view partly outside its viewport is padded with dark grey, so the pane's
coordinates stay the view's (up to 24 Mpx; past that only the part that is there is sent). The metadata maps a point in the picture onto the
page: `deviceWidth` and `deviceHeight` are the view's size in its own units (what `DOM.getNodeForLocation` takes), `pageScaleFactor` is 1 and
`offsetTop`, `scrollOffsetX` and `scrollOffsetY` are 0, so the frontend's `x / pageScale + scroll` is the view's own coordinate. The picture's
pixel size may differ from `deviceWidth` (a view under a scale of 2 is twice the size, the editor's preview is shown smaller than its size,
and `maxWidth` and `maxHeight` shrink it); the frontend uses image width over `deviceWidth` as the zoom, so that is safe.

Frames. The picture is read back with `Viewport::get_texture()->get_image_async()`, never a synchronous read, so the game does not wait for
the GPU. The reading is queued, and a queued read runs in `RenderingServer::draw()`; the editor's low processor mode draws nothing when
nothing changed, so `Main::force_redraw()` is called with it (without it no frame ever came). The cutting, conversion to RGB8, hash, resize,
JPEG or PNG encoding and base64 run on a `WorkerThreadPool` task, and the main thread only starts the read and sends the result. Only one
frame is unacknowledged per client: `Page.screencastFrame` is sent with `CdpSession::send_event_always()` (a frame needs no domain to be
enabled), `sessionId` counts up, and `Page.screencastFrameAck` with that id lets the next one through (any other id, or an ack when none is
in flight, is ignored and answered as success, which is what Chrome does). A client that does not acknowledge holds back nobody else: the
picture is made once for all and each client has its own state. Nothing is sent when the page has not changed: the two-seed 64-bit hash of the
cut RGB8 pixels is compared with the last one sent to that client. The page is looked at only when something says it may have changed (the
view's update serial, its transform or size, an animation, a pending ack), at most every 33 ms, plus a heartbeat every 250 ms and a second of
looking after a change; an idle page therefore costs a few reads a second at most, and `everyNthFrame` is counted against
`Engine::get_frames_drawn()`. Format `jpeg` (default) or `png`, `quality` 0 to 100, `maxWidth`, `maxHeight` 0 to 8192, `everyNthFrame` at least
1; anything else is -32602. A frame over 8 MiB of base64 (a quarter of the debugger's message limit; the relay splits output into 1M-character
pieces and `CdpServer::MAX_OUTPUT_BYTES` is 32 MiB) is halved until it fits. A readback that has not arrived in 5 s is dropped and tried
again. `Performance.getMetrics` has `ScreencastSamples`, `ScreencastFrames` and `ScreencastBytes`, which is how the tests see that nothing
runs while no client has asked (and that nothing is read back after `stopScreencast`, a disconnect, a page change or the page being freed).

Refusals. `Page.startScreencast` and `Page.captureScreenshot` answer -32000 with the reason, and never wait: no view, a headless display
server, or the dummy renderer (these draw no picture) refuse both; a screenshot also refuses a view that is not visible, a minimised window,
and a page that has drawn no frame for 500 ms (a game stopped at a breakpoint: its debugger loop does not poll the page, which is how that is
told). A view that is hidden after a screencast began sends `Page.screencastVisibilityChanged` and no frames until it is shown. A screenshot
is synchronous (`get_image()`), in png, jpeg or webp, with `clip` (`x`, `y`, `width`, `height`, `scale`, in the view's units, at most
100,000 square).

Input. A mouse or touch event of the pane is built as an `InputEventMouseMotion` or `InputEventMouseButton` with the view's local position
and handed to `view->gui_input()`; it does not move the game's pointer, does not go through the `Input` singleton, and does not touch the
focus of the window. A wheel is a `WHEEL_UP/DOWN/LEFT/RIGHT` press and release (the factor is the delta over 100), the pointer leaving (or the
client stopping or going) sends `NOTIFICATION_MOUSE_EXIT` and lets go of a held button, and keys carry the virtual key codes of the
frontend (`windowsVirtualKeyCode`) with the modifier mask (Alt 1, Ctrl 2, Meta 4, Shift 8), `char` and `insertText` giving text.
In the editor's UI-screen preview the editor draws its own highlight over the hovered element and keeps the clicked one selected, so the
picture shows them: a hovered box is its colour blended with that tint, and a click in the pane selects the element as a click in the
preview does.

Tests. `screencast_test.mjs` (page `pic.html` in the editor, then a running game with views of other sizes, a scale of 2, a `CanvasLayer`, a
`SubViewport`) and `screencast_headless_test.mjs` (an editor run with `--headless`) are parts of `run.sh`; `image_decode.mjs` decodes
the PNG and JPEG frames to check sizes and colours. Each check was seen to fail with the code broken: acknowledgements, the unchanged-hash
skip, the picture area, the stop, the headless and visibility and breakpoint refusals, `everyNthFrame`, the metadata, the padding, the
pointer leaving, the clip, the click position and the key map.

Test: `overlay_test.mjs` is the fourth part of `run.sh` (page `layout.html`). It reads what the editor really has (`get_layout_state()`:
the elements the overlay drew, its settings, colours and labels; `get_preview_state().emulation`: the view's and the toolbar's size,
the view's five preferences and raster scale) and the page itself through `CSS.getComputedStyleForNode` on a probe element that has a
rule for each media feature; the page's file, the undo history and the project's metadata file are compared before and after each part.
The editor plugin has `layout_tick`, `layout_state`, `user_size`, `open_page`, `click_at`, `history` and `metadata` commands.

### The console (task 435)

What an `HtmlView` has to say about itself is kept in the view, in `HtmlConsole` (`view/html_console.*`, `view/html_view_console.cpp`), and
not in the editor plugin, so a running game can show it later by the same accessors (`HtmlView::get_console()` and the C++ call
`console_page_entry()`). There is no script API: nothing here is for a page author to call, so there is no class XML to write, and the
agent guide only says what the author will now see. The list is bounded (256 entries; a text is cut at 2000 characters, a stack at 16
frames). An entry has a level, the text, the event type, a label for the element (`button#buy.primary`), the handler (`on:click="buy(item)"`,
`listener of 'click': Shop::buy`, `a handler of the signal 'html_event'`, `a data binding`), a stack of script frames with file and line,
the page's own line for an inline handler, a count and the times. A failure that repeats (same level, element, event, handler and text, among
the last 32 entries) is the same entry with a higher count and a new revision, never a second row, so a handler that fails on every frame
cannot fill the list.

Everything the engine printed to the Output panel is still printed. The console is a second record. The engine's warning for an inline handler
that cannot run stays once per handler; the console is told every time (the count rises).

How a failure is caught, case by case:

1. A listener whose object was freed, or that lost its method, is an entry each time the event reaches it (the engine warns once).
2. An inline `on:*` handler that fails every time (no such method, a receiver that is not there or was freed, an argument that does not
   evaluate, wrong argument count) is an entry with a count; the one engine warning is printed after the entry exists.
3. A GDScript error raised inside a handler is not a return value (the call still reports OK): it reaches `ErrorHandlerList`. One handler
   is installed once at module start (`HtmlConsole::install_error_tap()`; adding and removing handlers takes a global lock, so it is never
   done per call). Around every handler call the view sets a `HtmlConsole::Scope` (a thread local pointer: the view's `ObjectID`, the event,
   the handler, the kind; a few stores and no allocation or string work). The tap takes errors raised on the thread that has a scope, asks
   `ScriptServer::capture_script_backtraces()` for the frames and makes the entry. Errors on other threads, outside a scope, or raised while the
   view prints about itself (`OwnPrint`) are not an event's, and a guard stops the tap from re-entering itself. A scope may point at an
   `OnHandler` that a handler removes (it removes its own element, or loads another page): `HtmlConsole::detach_handlers()` clears those
   pointers before the handlers are erased, and the entry is still made with what was copied at that moment.
4. After an `await` the engine returns the call at once with a `GDScriptFunctionState`, and the error comes later from a resumed function with
   no event in sight. The view remembers that handler (view, function, script file, event type and element; at most 64) and when an error
   with no scope arrives on the main thread whose backtrace has that function in that file, the entry says "ran after an await" and that the
   event is the latest that started this handler, not necessarily the one that failed. It is a match by name: two handlers of one function
   awaiting at once share the last event, and an error in a function the handler only calls after resuming is found only when that function
   is the awaited one. Said so in the entry, not hidden.
5. A failing component method and a failing call with the wrong arguments carry the reason from `Variant::get_call_error_text()`.
6. The signals the view emits for an event (`html_event`, `ui_sound_requested`, `file_dialog_requested`, `haptic_requested`) and the form
   binding write-back (`bind:value` on `input`) run in a scope of their own kind, so a failing handler of the signal or a failing setter on
   the model is that event's, with the handler named as "a handler of the signal ...".

The view's other warnings (a binding that cannot be read, a missing media or template file, a component script that does not load, a child
Control no slot names, a document that does not parse) are entries with a level, the element and a link to the file and line. Style warnings
are not stored: `get_css_warnings()` is asked for on demand by the CDP layer (debounced by the page's reload count).

CDP (`editor/cdp/cdp_console.*`; the Runtime and Log domains live there, not in `cdp_browser.cpp`). The delivery is by revision and serial,
polled with the rest of the listener: each session keeps how many occurrences of each entry it was told of (`CdpConsoleState`, in the
`CdpSession`, so it goes with the session and `session_closed()` has nothing to do for it). `Runtime.enable` and `Log.enable` replay what
the page already held. An event entry whose element is still in the page is `Runtime.consoleAPICalled` (`error` or `warning`) with separate
arguments (a fixed first word, because the frontend reads the first argument as a format string and nothing a page wrote may go there; the
event; the reason; the handler; the element as a node `RemoteObject`, which the frontend turns into a link by `DOM.requestNode` and selects
in the Elements panel; a count line) and a `stackTrace` whose frames have `file://` URLs. One whose element is gone and whose level is an error
is `Runtime.exceptionThrown`. The page's own entries, and the style warnings, are `Log.entryAdded` with `url` and `lineNumber` (zero based, as
the protocol has it). `Log.clear` and `Runtime.discardConsoleEntries` clear for that client only: it is not told of the old entries again,
and an entry that repeats afterwards is shown again with its new count. The frontend counts the error and warning messages itself, so the
toolbar's error count needs nothing more. The location link of a message is in its expanded stack (the arrow), not on the right of the
collapsed row. Script links are `file://` URLs: there is no `Debugger.scriptParsed` or `getScriptSource`, so clicking one opens the
frontend's own "file not found" rather than the source.

`Runtime.evaluate` understands `$0`, `$('selector')`, `$$('selector')`, `document.querySelector('selector')` and
`document.querySelectorAll('selector')`, strictly: one call, a string literal in quotes (escapes `\\`, `\'`, `\"`, `\n`), an optional `;`,
at most 1024 characters of selector and 4096 of expression, no NUL. A valid query gives a node `RemoteObject` (null for no match) or a
`NodeList(n)` array whose items `Runtime.getProperties` lists (at most 2000 nodes, 32 lists per client; the oldest are forgotten). Anything
else is answered, in the UI screen's preview, with a result and `exceptionDetails` that it runs no expressions (a running game's page runs a Godot
`Expression`: "Values in the console", below); a query with a bad selector or a syntax slip is a `SyntaxError` and bad parameters are `-32602`.
`Runtime.callFunctionOn` does one thing, the edit of a value in an opened object of a game ("Changing things in the console" below); any other function is the console's red error.
`Log.startViolationsReport` validates its config and does nothing (there are no long tasks to report).

What the preview does not run. The editor's preview sets `script_handlers_enabled` to false and binds the page to its `html-sample-model`;
`on:*` handlers do not run, the scripts of components that are not `@tool` do not run, and the listeners a script adds are not there. So the
console says to a client that attaches, once, as an info message, that the preview does not run the page's scripts and what it does list.
An event handler's error can therefore only appear in a game (or from the test plugin, which adds a listener itself), not from clicking in
the preview; this is stated and not hidden, and the machinery is there for the game relay.

Known gaps. An error after an `await` is attributed by function and file (above). The warnings of the
parser, layout and paint code (printed by the engine, outside any event) are not entries; a `@font-face` file that cannot be loaded is one. An entry made for an element in an earlier
document shows the element's label and no node link. A handler that raises an error in a native method (`ERR_PRINT` in C++) is an entry with
the engine's text and the file and line in it. Cost: a successful dispatch pays the scope (thread local store and a few fields) and one class
name check on a returned object; measured on 100,000 headless clicks it is 0.05 to 0.15 microseconds on 5.3 to 6.6 per click.

Test: `modules/html_ui/tests/test_html_ui_console.h` (`[HtmlUI][Console]`, one case per case above and for nesting, removal, other threads,
the page's own entries and the bound) and `console_test.mjs`, the fifth part of the CDP `run.sh` (page `console.html`); the editor plugin has
a `console_fire` command that adds a failing listener (a script error, or a freed object) to an element and clicks it.

### The accessibility tree and the files of a page (task 434)

`Accessibility` (`editor/cdp/cdp_accessibility.{h,cpp}`) answers `enable`, `disable`, `getRootAXNode`, `getFullAXTree` (`depth`),
`getChildAXNodes`, `getAXNodeAndAncestors`, `getPartialAXTree` (`fetchRelatives`) and `queryAXTree` (`accessibleName`, `role`) from the
model the view builds for a screen reader (`A11yTree`, `view/html_accessibility.cpp`): the same roles, names, descriptions, states and
relations, so what DevTools shows is what a screen reader is told. The model is built by `Accessibility::build()` into the client's own
copy when it asks (and again when the document, the focus or a second changed), never by the view's per frame work: a page with no client
that has the domain pays nothing, and the view's own tree, speech queue and sync with the accessibility server are not touched. A node is
named by the protocol number of its DOM node, with `:before`, `:after` or `:marker` for generated content, which the tree lists as static
text of its own and which has no `backendDOMNodeId`. Roles are ARIA's names, with `RootWebArea` for the document, `StaticText` for text and
`generic`. The name carries one `sources` entry where the page says where it came from (`aria-labelledby`, `aria-label`, `alt`, `title`,
else the content); it is read from the attributes and is a best guess for a name the builder composed in some other way. Properties
(`focusable`, `focused`, `disabled`, `invalid`, `level`, `checked` as a tristate, `expanded`, `selected`, `valuemin`, `valuemax`,
`valuetext`, `hasPopup`, `orientation`, `live`, `atomic`, `modal`, `readonly`, `required`, `keyshortcuts`, `roledescription`, `url`, and the
relations `labelledby`, `describedby`, `controls`, `flowto`, `errormessage`, `activedescendant` with the related nodes and their text) come
from the node. An element the tree does not expose (a plain `div`, content that is not rendered, `aria-hidden`) answers as an ignored node
with `ignoredReasons` (`notRendered`, `ariaHiddenElement`, `ariaHiddenSubtree`, `presentationalRole`, `emptyText`, `uninteresting`) and the
nearest exposed ancestor as its parent, so the Accessibility pane has something to say for every selected element. When the document is
loaded again (every edit of the source), a client that enabled the domain is sent `Accessibility.loadComplete` with the new root, and the
frontend reads the tree again. The Elements panel's "Show accessibility tree" switch and the Accessibility pane both work. Limits: there
are no `nodesUpdated` events between reloads (a change the page makes to itself is read when the frontend asks again), `pressed` is not
modelled, and the tree has only what an exposed node has: a hidden node's name is not computed.

The files of a page (`editor/cdp/cdp_resources.cpp`). The engine keeps no list of what a page loaded, so `Page.getResourceTree` reads it
from the page when asked: the linked and `@import`ed style sheets, the `src`, `srcset`, `poster`, `data` and `href` of `img`, `input`,
`video`, `audio`, `source`, `track`, `script`, `embed`, `object`, `iframe` and `link` (icons, preloads), and every `url()` of the style sheets,
`<style>` elements and `style` attributes (comments skipped), resolved against the file that wrote them as the view does. `data:` urls,
`http:` urls and fragments are not files. A file is listed once, with its type (`Stylesheet`, `Image`, `Font`, `Media`, `Script`, `Other`), its
mime type from its extension and its size; a file that is missing, or that `html_ui/security/allowed_roots` does not let the view read, is
`failed`. `Page.getResourceContent` answers only for the page (as the screen has its text now, an unsaved edit included) and for a listed
file that is not `failed`: a style sheet as text from the screen's own text, other text types as text, the rest base64. Nothing outside the
list can be read, however the url is written. The Sources panel's Page tree and the Application panel's Frames list therefore show the
page, its sheets, pictures and fonts. A file only a script or a binding names is not on the list. `CSS.getPlatformFontsForNode` (the Computed
pane's "Rendered Fonts") gives, for the text directly in an element (white space collapsed, at most 20,000 characters), the font each
character is drawn with: the first font in the style's chain with a glyph for it (`FontResolver::resolve_for_char()`, and the text server's
`font_has_char()`), with the family and style the font file names, a glyph count, and `isCustomFont` when the font is one of the page's
`@font-face` files (`FontResolver::is_face_font()`, by name and style name, so two fonts that share both are not told apart).

Test: `modules/html_ui/tests/test_html_ui_cdp_domains.h` (`[HtmlUI][DevTools]`: a stub page and the command table, no editor) and
`a11y_test.mjs`, the sixth part of the CDP `run.sh` (page `a11y.html`, with a font, a picture and a missing file).

### Events, data and the pointer (task 432)

Three questions about an element, answered by the view on request (`view/html_view_devtools.{h,cpp}`: `HtmlView::get_listener_infos()`,
`get_binding_infos()` and `explain_pointer()`, C++ only, so there is no script API and no class XML), and shown by DevTools
(`editor/cdp/cdp_events.cpp`). A view that nobody asks pays nothing: no state is kept for them, and the on-demand code reads what the view
holds anyway.

Handlers. `get_listener_infos()` gives, in the order the dispatch runs them, the `on:<type>` attributes (the value as written, the method and
receiver parsed by the function the dispatch uses, the line of the attribute in the page, and the method's script and line when the target
is found: what the first event resolved, else where it would look: the component's script, the view's, the scene owner's, a model) and then
the listeners a script added (`add_event_listener()`: type, capture, the object's class, the script and line of the method, a lambda as
`<anonymous lambda>`, and `freed` when the object is gone). `enabled` is `script_handlers_enabled`: in the preview it is false, so the pane
says "handlers do not run in this preview" and does not claim a method is missing. `DOMDebugger.getEventListeners` answers one node, or its
subtree (`depth`, -1 for all, at most 2,000 elements), with the handler as a `function` object (`fn:N`, whose `[[FunctionLocation]]` is its place),
the page or the script as a script the client was told of (`Debugger.scriptParsed`, sent as the listeners are listed, only to a client that has
the Debugger on; `Debugger.getScriptSource` gives the text of those scripts and no other file; the page's text is the screen's own, an
unsaved edit included). So the Event Listeners pane lists them with a link to `page.html:17` or `script.gd:5` that opens in Sources. An
inner class of a script has no file of its own and is listed by class and method. Not supported, and refused with the reason: breakpoints,
pausing and DOM, XHR and event-listener breakpoints (there is no JavaScript to stop in). The `html_event` signal is not an element's listener
and is not listed.

Data. `get_binding_infos()` gives each `bind:*` attribute of the element, its expression (for `bind:for`, the list after `in`) and what it reads
now, evaluated where the element is (a row reads its own row), or why it cannot (`unavailable` when there is no model yet or the path is not
there). DevTools has no panel for data, so it is shown where DevTools shows an element's own data: the Elements panel's **Properties** pane lists the
element's `listeners`, `bindings` and `pointer`, and in the Console `$0.bindings` (and `$('selector').bindings`, `document.querySelector('selector').bindings`) is an array
of rows, each closed as `bind:text="player.name" = Ada` and open as the attribute, the expression, and the value, a list or object as
something that can be opened. They are not in the editor's own panes: the preview binds the page's `html-sample-model` and not a game's
model, so the values are the sample's, and what a developer wants (the live values of a running game) belongs with the game page of the
second phase of task 406. Both are `Runtime.getProperties` of the element's object (`listeners` and `bindings` only when there is something, `pointer`
always). Up to 512 objects a client holds are kept (the oldest is forgotten first); a value that is
an Object is shown by its class name, never opened.

The pointer. `explain_pointer(node, point)` (the centre of the node's box by default) asks the hit test, the same one a click uses
(`_node_at()`), and explains by what it finds: the click `lands` on the element, `bubbles` (it lands on something inside and reaches the
element as the event's current target), or is `blocked`. The reasons it can give, each as a sentence: the view ignores the mouse
(`mouse_filter`) or is not visible; the element has no box (`display: none`, a false `bind:if`, a parent not rendered); the box has no area;
`pointer-events: none` and `visibility: hidden` (the click goes to what is under); an ancestor with `content-visibility: hidden`; an
`inert` subtree, a modal or `HtmlView.inert` (the event is dropped and nothing under it gets it, judged on the element the point reaches);
`disabled` (note that the engine still runs the click listeners of a disabled control and skips only the control's own action, unlike a
browser); an ancestor with `overflow` that does not contain the point (scrolled or cut out of view); and another element on top, with its
z-index or "positioned". Also `hit`, `coveredBy`, `clippedBy` as elements and `clickHandlersFromHit`: the elements from the hit up to the root
that have an `on:click` or a click listener. They are shown by `$0.pointer` as an object whose elements are links into the Elements panel.

Console members. `Runtime.evaluate` takes `.listeners`, `.bindings` or `.pointer` after `$0`, `$('selector')` or
`document.querySelector('selector')` and nothing else (a list has no members; any other member is a `TypeError` that names the three; a
member of nothing is the browser's "Cannot read properties of null").

Limits. The preview runs no handler, so what is listed is what the page declares; a game's handlers (and `html_event` listeners that a game's
script added) come with the relay. The click report is for one point (the centre, or a given point) and for the current layout: it is not a
trace of an event that has happened, and a hover or press changes nothing in it. An element's other properties (the ones a browser lists:
`className`, `offsetWidth`, ...) are not there, and `Runtime.callFunctionOn` stays the no-JavaScript error (but for the edit of a value, "Changing things in the console").

Test: `modules/html_ui/tests/test_html_ui_devtools_events.h` (`[HtmlUI][DevTools][Events]`: the view's three answers and the command table)
and `events_test.mjs`, the seventh part of the CDP `run.sh` (page `events.html`; the editor plugin has an `add_listener` command that adds
a listener of its own script, `quiet_listener.gd`).

### Animations (task 431)

The Animations panel, the keyframes in the Styles pane, and the timing edits, on the preview only (a running game has them through its own page, below).

The Animation domain (`editor/cdp/cdp_animation.cpp`) describes the CSS animations and transitions the view has (`HtmlView::get_animation_snapshots()`,
`view/html_view_devtools.cpp`, C++ only: the engine's `get_animations()` for the document, with no `HtmlAnimation` handle made, because a handle
retains an animation after it ends and a tool must not change what it looks at). An id is `anim:<uid>` of the engine's animation. The object is
the protocol's: `type` is `CSSAnimation`, `CSSTransition` or `WebAnimation`; `source` has the delay, end delay, duration, iterations (left out
when infinite), direction, fill and the effect's easing; `source.keyframesRule` has the name and the offsets of the keyframes, each with the
easing of `animation-timing-function` (which is the keyframes', not the effect's, as in a browser), read from the `@keyframes` rule for a CSS
animation and the two ends for a transition. Times are rounded to a thousandth of a millisecond.

Events. A client that enabled the domain is told by `cdp_animation_deliver()` (called from the screen's poll, at most every 50 ms for
each client): `animationCreated` and `animationStarted` for an animation it has not been told of, `animationUpdated` when the timing or the
keyframes of one it knows changed (a style edit: the engine keeps the animation and its id), and `animationCanceled` when it is gone. The
poll costs one loop over the sessions while no client has the domain on, and nothing is kept in the view: the state is per client
(`CdpAnimationState`).

Controls. `setPaused` and `seekAnimations` call the engine's own animation commands (`HtmlView::control_animation()`, the same as `pause()`,
`play()` and `current_time` of a handle). `setPlaybackRate` is one number for the whole page, `HtmlView::animation_time_scale`, which
multiplies the frame time the animations' clock advances by (so it also slows transitions and animations nobody looks at, as the browser's
does); 1 is the default, the last client leaving or `Animation.disable` puts it back. It is not a setting of the page and is never saved.
`resolveAnimation` has no object to give (there is no JavaScript) and says so; `releaseAnimations` is a no-op, as no client holds anything.

Timing is source. `setTiming` is an edit of the page's text: `animation-duration` and `animation-delay` (`transition-duration` and
`transition-delay` for a transition) go through the designer's patch engine (`DesignerPatch::plan()`, the same that places a drag in the
visual page designer): the declaration of the property that wins the cascade is changed, a longhand is added after the shorthand of the
rule that sets `animation` or `transition`, else the element gets a rule or its style attribute. One undo step, the preview reads the page
again and the client is told `animationUpdated`. Only a value that changed is written (the panel sends both ends of the bar). An
element with several animations (`animation: a 1s, b 2s`) is refused with the reason: those properties are lists with one value for each,
and one number cannot say which; the Styles pane edits the list. An animation made by a script has no rule and is refused (the preview does
not run page scripts anyway).

Keyframes in the CSS domain. `CSS.getMatchedStylesForNode` lists, in `cssKeyframesRules`, the `@keyframes` rule of each name in the element's
computed `animation-name` (of two with one name the later in the cascade's order, like the engine), with each keyframe's key text and
style: both have the source range, so the Styles pane edits them. `CSS.setKeyframeKey` replaces the key (`from`, `to`, a percentage from
0 to 100, or a list; anything else is refused before the file is touched); `CSS.setStyleTexts` accepts the range of a keyframe's declarations
as of a rule's, a switched-off declaration being a comment as in a rule. `CSS.getAnimatedStylesForNode` is read only: the properties each
running animation changes, with their value now (`animationStyles`), and those of running transitions (`transitionsStyle`). The keyframes
are parsed with `css_parse_stylesheet()`, as the engine reads them: the editor's own sheet scan does not parse keyframes.

Not done: a keyframe's own `animation-timing-function` (the animation's is shown for every keyframe), adding or deleting a keyframe from the
panel (the Styles pane's `+` adds a style rule, not a keyframe; the editor's Keyframes panel does), and the animations of a running game.

Tests: `tests/test_html_ui_devtools_animation.h` (`[HtmlUI][DevTools][Animation]`: the snapshots, the delivery and its poll interval, the rate,
pause and seek, the timing edit and what it refuses) and `animation_test.mjs`, the eighth part of the CDP `run.sh` (page `animations.html`).

### Performance (task 433)

What Chrome's own DevTools needs from a target that is not a browser, found by trying the Performance panel (Chrome 159): `Tracing.start`
with `transferMode: ReportEvents`, `Tracing.end`, then `Tracing.dataCollected` chunks (`value`: trace events) and `Tracing.tracingComplete`;
`Profiler.start`/`stop` for the CPU profile it starts with a recording (any answer with a root node will do); `Tracing.getCategories`,
`Tracing.recordClockSyncMarker`; and `Performance.enable`/`getMetrics` for the Performance monitor. The panel needs the trace to have a
`TracingStartedInBrowser` event naming the frame and its url, the process and thread names (`CrRendererMain`), and then complete (`ph: X`)
`RunTask` events with `UpdateLayoutTree`, `Layout`, `PrePaint` and `Paint` inside. With those the Main track, the Summary by category,
the Bottom-up and the Event log work; there is no GPU or network track, and the screenshots track is empty.

`editor/cdp/cdp_performance.cpp` builds all of it from `HtmlView::get_update_sample()` (`view/html_view_devtools.cpp`): the microseconds of
the last update's stages (the same `update_timings` that `get_update_stats()` reads, measured by `_update()` for every update whether
anyone looks or not) and what the update did (elements restyled, whether layout ran and was full or partial, whether it painted, whether
animations were running, the number of boxes and display ops). **Nothing is added to the view's frame**: the editor's poll
(`HtmlUICdp::poll()`) reads the sample once for each editor frame, for each client that enabled Performance or is recording, and
`cdp_performance_deliver()` loops over the sessions and returns when none did.

Limits of that, stated so a reader of the trace is not misled:
- One update is read for each editor frame (the view's update serial says how many were missed: they are counted, `UpdateCount`, but have no
  event). At 60 Hz with updates every frame that is all of them.
- The view stores no clock for an update, so an event's start is the time of the poll minus the update's measured total, kept after the
  end of the previous event. Durations are the engine's own; starts are accurate to about a frame.
- The cause of an update is not tracked for each mutation. What a trace shows is what the engine knows after the fact: `UpdateLayoutTree`'s
  `elementCount` is the elements restyled, `Layout`'s `beginData` has `partialLayout` (an incremental layout, the page around a confined
  region kept) and `totalObjects`, and `dirtyObjects` is the box count for a full layout and 1 for a partial one (the real number is not
  kept). Stacks and the initiator of an event are empty: there is no script.
- The Profiler's profile is empty (a root node, no samples): the preview runs no script. `Tracing.requestMemoryDump` is refused.
- The trace is kept in memory in the session up to 200,000 events, then `dataLossOccurred` is true.

`Performance.getMetrics` has the browser's names (`Timestamp`, `Documents`, `Frames`, `JSEventListeners` (the `on:*` attributes),
`Nodes`, `LayoutCount`, `RecalcStyleCount`, `LayoutDuration`, `RecalcStyleDuration`, `ScriptDuration` (always 0), `TaskDuration`), counted
from when the client enabled the domain, and the preview's own: `DisplayListDuration`, `PaintDuration`, `PaintCount`, `UpdateCount`,
`RestyledElements`, `Elements`, `LayoutBoxes`, `DisplayOps`. A page with a running animation counts a style recalculation for every update.

`Overlay.setShowPaintRects` turns `HtmlView::set_debug_draw(DEBUG_DRAW_PAINT_FLASH)` on or off (the same mode the editor's debug draw has: the
regions an update recorded again flash red and fade). It does nothing when another debug draw is on, and the last client leaving turns it off
(`cdp_performance_reset()`). The other compositor overlays (frame rate, layout shift regions, scroll bottlenecks) stay accepted and empty.

Not done: an event for each phase inside the paint (display list replay, canvas items); the GPU.

Tests: `tests/test_html_ui_devtools_performance.h` (`[HtmlUI][DevTools][Performance]`: the sample, the sums, a trace and its sending, one event
for each update, the profile, the paint flashing) and `performance_test.mjs`, the ninth part of the CDP `run.sh` (page `animations.html`).

## Chrome DevTools on a running game (task 406, phase 2)

While a project runs from the editor, the listener's list has one target for each of its HtmlViews beside the page of the UI screen. The game
answers for itself: Run Project starts the editor's own binary, so every domain is already in the process that has the page. The editor only
carries the text, over the debugger connection that is there anyway; the game opens no socket.

- `editor/cdp/cdp_view_page.{h,cpp}` (`CdpViewPage`): what the page of the UI screen (`HtmlUICdp`) and a page of a game share: protocol node ids,
  the snapshot the clients were told of, the DOM events of a change, emulation.
- `editor/cdp/html_ui_cdp_games.cpp` (`HtmlUICdp` as the server's `CdpRelay`): the targets, one relayed connection per client, the messages
  both ways, and the files. A target's id is a hash of the listener's id, the debugger session and the node path: hard to guess, and the same in
  the next run, so DevTools' Reconnect works.
- `editor/cdp/game_devtools.{h,cpp}`: in the game, `GameDevTools` (an internal node of the root window, made when the first client attaches) and one
  `GamePage` per view, keyed by node path: the view of a scene that is loaded again is a new document of the same connection.

A script can change a page at any time, so the page is compared with what the clients know before each message is answered, and otherwise at most
every 100 ms, and less often when a comparison is slow (it may take a twentieth of the time). `CdpTreeDiff::compute_same_document()` needs no
guessing: a node is the same when its place in the arena and its generation are. Among siblings, the longest run still in the old order keeps its
ids, and the rest are sent as removed and inserted. Messages are handled in the debugger's capture, which also runs in the break loop, so a game
stopped at a breakpoint answers; answers go out at once, in pieces of a million characters at most (the debugger's message limit is 8 MiB).

What an edit does: a rule of a style sheet is applied to every live view that uses the file, and `cdp_write` asks the editor to write it, which it
does through `_commit_files_text()` (an undo step, open buffers, the preview) only when the file still says what the game had; otherwise the client
gets a warning in its console. Edits of elements, attributes, text and the style attribute are made in the game only: the game's tree is what
its scripts made of the file, so there is no place in the file to write them to. DevTools' undo works for both.

Tests: `game_test.mjs`, the tenth part of the CDP `run.sh` (a real game run by the editor), and `[HtmlUI][DevTools][Game]`.

### DevTools on a device (task 655)

The same relay works for a game that is not started by this editor: an export on a phone, a handheld or another PC, connected to the editor's
remote debugger (`--remote-debug tcp://host:6007`, "Deploy with Remote Debug", or `adb reverse tcp:6007 tcp:6007` for a cable). The device
**connects out**: it opens no socket, so there is no port to bind, nothing to find on the network and nothing that a router or a phone's
firewall has to allow. The desktop browser attaches to the editor's listener on 127.0.0.1, as for a local run. The editor owns the files: an
edit goes from the game as `cdp_write`, and `HtmlUICdp::_game_write` patches the file (only a `res://` .css/.html/.htm file, and only when it
still says what the game had). The game never writes a file.

What was added for it:

- **Compiled in a debug template.** `SCsub` builds the game's half (`editor/cdp/` without `html_ui_cdp*.cpp` and `cdp_debugger.cpp`, and the
  text patching under `editor/` that a style edit uses) when the target is `template_debug` and `html_ui_device_devtools=yes` (the default),
  and defines `HTML_UI_DEVICE_DEVTOOLS`. A release template has none of it, because it has no remote debugger (`html_debugger.cpp` is
  `DEBUG_ENABLED`). The Layout pane's grid and flex overlays are the editor's drawing and are not in the device build: a client may ask for them
  and nothing is drawn on the device.
- **A debug template links.** `view/html_binding.cpp`, `html_api_check.cpp` and `html_view_input.cpp` call `lang_nearest_names`,
  `lang_edit_distance` and `LangCatalog::get_event_names` in their `DEBUG_ENABLED` hints, and `language/` was built only into the editor, so a
  `template_debug` of the module did not link at all (a release template does not use them). The spelling functions now live in
  `language/lang_suggest.cpp`, and `SCsub` builds it with `lang_catalog.cpp` into every `template_debug`. The console's statements
  (`cdp_snippet.cpp`) choose between their readings by compiling them: an export has no editor language to ask, so it compiles with a GDScript
  of its own.
- **Opt-in per export.** The export option `html_ui/devtools/enable` (`HtmlUIExportPlugin`, **on by default**, with a warning in the export
  dialog while it is on: it is the user's decision of task 655 that DevTools is on in debug exports and can be turned off). A **debug** export with it on carries `res://.godot/html_ui_devtools.json`, a fresh 128-bit token, and the editor
  keeps the token in the project's editor metadata (`html_ui/devtools_device_tokens`, the last 16). A **release** export carries no token unless its own,
  separate toggle is on (`DevToolsPairing::export_config`, `p_enabled_in_release`, with a loud message for the export log; the file then says
  `release_opt_in`, which `parse_config` requires, so a stray file never turns it on). That toggle is **not offered in the export dialog yet**: a
  release template has no remote debugger (`--remote-debug` aborts, `EngineDebugger::initialize` is `DEBUG_ENABLED`), so a release game cannot
  connect out, and the device half is compiled into `template_debug` only. Without a token file the half is inert: `DevToolsPairing::load()` is
  one environment read and one `FileAccess::exists` at start-up, only when the game has a debugger connection, and the pages, the node and the
  output log are made only after a paired `cdp_open`.
- **Pairing** (`view/html_devtools_pairing.{h,cpp}`, the messages are in its header): before anything else the editor sends `cdp_hello`, the game
  answers with a key id (the first 16 digits of the token's hash) and a nonce, the editor answers with a proof (the token never goes on the wire),
  and the game answers with its own proof, which the editor checks too, so a game that merely claims to be paired is not believed. Until then the
  editor does not list the game's pages, drops its `cdp_out` and `cdp_write`, and sends it nothing; the game, for its part, acts on no `cdp_`
  message but the pairing. Five wrong proofs lock the game until it is started again; a challenge is answered once.
- **Tokens.** An export's token is the one in its pack. A game the editor runs (Run Project) gets the editor's own token in its environment
  (`GODOT_HTML_UI_DEVTOOLS_TOKEN`, made when `HtmlUICdp` is, so before the first run), which is how the local flow is paired with no setup; a
  game started by hand with `--remote-debug` and no token is not offered to DevTools (it says so, and the editor prints that in verbose mode).
- **One client.** A game that pairs through an export's pack takes one DevTools client at a time; a second is closed at once. A game run by the editor
  still takes several.

Limits, said plainly: the debugger's connection is not encrypted and has no login of its own, so after the pairing whoever can sit on the path
can read and alter what goes over it. The pairing keeps a stranger who reaches the debugger port from opening DevTools or having a file written, it
does not hide the traffic. Use USB or a network you trust. A token is per export and lives in the pack: whoever holds the export can read it, and
can then pair with this project's editor if it connects to it (which the editor's debugger port would allow anyway), but not with another.

Tests: `[HtmlUI][DevTools][Pairing]` (`tests/test_html_ui_devtools_pairing.h`): a wrong proof refused, the lock, a release export without its toggle carrying no token, the inert game, a release export with it, the
round trip of a style edit to a file through a stand-in for the device, and the one-client rule.

### DevTools on a release export (task 655, the release half)

A release template has no remote debugger (`--remote-debug` aborts, and the engine's debugger and its per-frame iteration are `DEBUG_ENABLED`), so
the route of "DevTools on a device" is closed to a release export. The user's decision (24 December 2026): a release export gets DevTools **only
when it is specifically enabled**. What was built is a small connection of the module's own, over which the messages of the debugger's route
(`cdp_hello`, `cdp_challenge`, `cdp_pair`, `cdp_paired`, `cdp_open`, `cdp_in`, `cdp_out`, `cdp_write`, `cdp_close`, `cdp_breakpoints`, and `views`)
travel unchanged. Nothing of core's debugger is used, and the pages, the protocol and the pairing are the debug half's.

- **The game connects out to the editor.** One WebSocket (`WebSocketPeer`, so the same code on a native build and on the web: the browser's
  own on the web, wslay on a native one; the transport underneath is TCP either way). It is the game's end that opens it: **the game has no
  listening socket.** Code: `view/html_devtools_link.{h,cpp}`, polled by `SceneTree::add_idle_callback`, only when the pack holds a release
  export's file. A message is one JSON text (`{"m": name, "a": [args]}`, `view/html_devtools_codec.{h,cpp}`); only the names above travel, at most
  64 arguments nested 8 deep, an unknown name or shape counts as a bad message (eight close the connection).
- **Off unless the export says so.** The export option `html_ui/devtools/enable_in_release` (default **off**, a strong warning in the export dialog)
  with `html_ui/devtools/release_editor_address` (`host:port`, default `127.0.0.1:9334`, validated: a name or IPv4 address and a port, nothing else)
  puts `res://.godot/html_ui_devtools.json` in the pack with the token, the address and a `release_opt_in` marker. Without the option there is no
  file, and the game's whole cost is one lookup of that name in its pack when the module starts: it registers no class, installs no print handler,
  polls nothing and opens no socket (`webgpu_tests`-style check in `tests/cdp_devtools/link_test.mjs`: the template run under `strace` makes no
  `AF_INET` socket at all with the option off, and with it on the only network call is the one `connect()` to the editor). The debug options do
  nothing for a release export, and the release option nothing for a debug one. A release template reads **no environment variable** for this
  (`DevToolsPairing::load_release()`).
- **The same pairing, both ways.** The editor's listener is the "game" that is connected to, so it asks first: it sends `cdp_hello` the moment a
  game is there, the game answers with a challenge naming its token's key id, the editor proves it holds that token, the game proves it back
  (`sha256(token | nonce | role)`, compared in constant time by `DevToolsPairing::equal`). A wrong proof makes the game answer `cdp_paired(false)` and
  **close the connection**; the fifth wrong proof (a counter that outlives the connection) stops the game connecting again. Until it has proved the
  editor holds the token the game acts on nothing but the pairing and sends nothing about itself (not even its views). The editor, for its part,
  lists nothing, relays nothing and writes no file for a game that has not proved it holds a token this project's editor remembers, and closes the
  connection of one the pairing refused, or one that has not proved it within ten seconds.
- **The editor's listener** (`editor/cdp/html_ui_cdp_link.{h,cpp}`, `CdpDeviceLink`) exists only while the editor settings
  `network/html_ui_devtools/enable` and `network/html_ui_devtools/device_link_enable` are both on (default off), bound to
  `network/html_ui_devtools/device_link_bind_address` (default `127.0.0.1`; `*` for every interface) and `device_link_port` (default 9334). A
  one-shot command-line run never listens. **One game at a time**: a second is closed at once (1008) and the first is not disturbed; at most four
  connections may be in their WebSocket handshake, each for five seconds. The game of the link is a debugger session of its own to `HtmlUICdp`
  (numbered from `CdpDeviceLink::SESSION_BASE`, 1 << 20), so listing, relaying and the write of a style edit to the project's file are the code of
  the debug half.
- **Build.** `SCsub` builds the game's half (the same file list as `html_ui_device_devtools`, plus `html_devtools_link.cpp`) into `template_release`
  when the scons option `html_ui_release_devtools=yes` (off by default) and `modules/websocket` is there, and defines `HTML_UI_RELEASE_DEVTOOLS`.
  Without it none of this is built, and the option in the export dialog does nothing. Size: see `webgpu_notes/guide/building.md`.

Limits, said plainly: the link is `ws://`, not encrypted, so after the pairing whoever can sit on the path can read and alter what goes over it. The
pairing keeps a stranger who reaches the listener from opening DevTools on anything, or having a file written, or reading a game. A token lives in the
pack: whoever holds the export can read it and connect to this project's editor with it if the editor's listener is on (but to no other editor), so
**an export made with the option on is a development build, never one for players**. A web export can reach `ws://127.0.0.1` from an https page
(a secure context may open it), but not a LAN address (mixed content): use an http page or the loopback.

Tests: `[HtmlUI][DevTools][Pairing]` for the codec, the address check and the release configuration, `[...][Link]` for the real listener against a
WebSocket client that plays the game (paired and listed, one at a time, wrong token and wrong proof closed and not listed, junk dropped, a handshake
that never finishes); `tests/cdp_devtools/link_test.mjs` for the whole flow with the native release template.

### Values in the console (task 669)

The Console of a game's page (`CdpPage::console_runs_expressions()`, true for `GamePage` and false for the UI screen's preview, where the editor
process is not a place to run what a client types) reads the live values of the running game. The design is the board document
`devtools-live-console-2026-12-23`: phase 1 (reading, task 669) and phase 2 (changing, task 670, "Changing things in the console" below). Code:
`editor/cdp/cdp_evaluate.{h,cpp}`, `editor/cdp/cdp_snippet.{h,cpp}` (statements), `editor/cdp/cdp_output.{h,cpp}`, and the routing in `cdp_console.cpp`.

- **What the frontend sends** (recorded from Chrome 159 against a game; the table is in the board document, "What the frontend sends"). At every
  key it sends `Runtime.evaluate` with `throwOnSideEffect: true` (`timeout: 500`, `generatePreview: true`) for the grey preview, and
  `Runtime.compileScript`, which only has to answer without an error. For completion it evaluates the text left of the dot into the object group
  `completion` and asks `Runtime.getProperties` with `nonIndexedPropertiesOnly: true`; for the first word it evaluates `globalThis` the same way and
  asks `Runtime.globalLexicalScopeNames`. A live expression repeats the evaluation four times a second (`throwOnSideEffect`, `timeout: 250`).
  Opening an object asks `getProperties` twice: `accessorPropertiesOnly: true` (answered with no rows, or each row is listed twice) and
  `ownProperties: true`. The edit of a value sends `Runtime.callFunctionOn` with `function(a, b) { this[a] = b; }`.
- **The language** is Godot's `Expression` (`CdpScope` is its base object, so a bare name is one of ours: `view`, `model`, `tree`, `root`, `scene`,
  an autoload, an engine singleton, a global class, `document` and `globalThis`, which are the scope itself). `$0` to `$4` are Expression's own
  inputs (the selected element, then the four selected before it, kept by `DOM.setInspectedNode`); `$_`, `$('x')` and `$$('x')` are rewritten
  outside strings to `_last`, `_q('x')` and `_qa('x')`. The five queries (`$0`, `$('x')`, `$$('x')`, `document.querySelector(All)()`, with
  `.listeners` and the other members) are still parsed first, exactly as before, and keep their node objects.
- **Two modes.** With `throwOnSideEffect` (the preview, a live expression, completion) Expression runs with const calls only and with a call filter
  (`PreviewFilter`) that refuses a method a script defines (a script's method is not const to Expression: it runs and may write), a Callable and a
  Signal; the utility functions that write (`print`, `push_error`, `randomize`, ...) are refused by name. The answer is `EvalError: Possible
  side-effect in debug-evaluate`, which the frontend shows as no preview. Without it, an Enter, every call runs as the game's own code would. A script
  error stops Godot's debugger at the line, so error breaks are switched off for the length of the call (`NoErrorBreaks`).
- **Remote objects** (`cdp_remote_object()`): numbers, booleans, strings and null by value; an Array (and the Packed arrays) and a Dictionary as an
  object with a preview; a built-in value (`Vector2`, `Color`, ...) as Godot's own text with its components as the properties; an `Object` by its
  script's class name, else the script file, else the engine class, with a preview of its script variables; an `HtmlElement` of the page as the node
  object `$0` already was. Values are held per client under `obj:N` ids (`CdpEvalState`, 512 at most, the oldest goes first); a RefCounted a client
  holds stays alive, an Object is held by id and checked on every use (a freed one lists a `[[state]]: freed` row). `releaseObject` and
  `releaseObjectGroup` free them, which matters because every preview makes one.
- **`Runtime.getProperties`** lists an Object's script variables first, then its engine properties that the editor shows, then the script's methods as
  functions, and puts `[[script]]`, `[[class]]`, `[[parent]]`, `[[children]]` and `[[signals]]` in `internalProperties`. An Array lists 2000 entries and
  its `length`, a Dictionary 2000 keys; `nonIndexedPropertiesOnly` leaves out the indexes. Reading calls the getters, as Godot's remote inspector does.
- **Phase 2** is the next part, "Changing things in the console".

#### The game's output

`CdpOutputLog` keeps the last 500 lines of what the game printed, from the moment it starts (`html_debugger_initialize()` installs a print handler and
an error handler when the game has a debugger connection, that is, when the editor ran it). It is the game's, not a page's: `GamePage::get_output_log()`
gives it to every page's sessions. A client that has the Runtime domain is told the last 200 on `Runtime.enable` and the rest once a frame as
`Runtime.consoleAPICalled` (`log`, `warning` or `error`) with the script and line of the call (a backtrace taken for the first 20 prints of a
16 ms window) as the stack trace. The text goes as the second argument after a fixed `"%s"`, so a `%d` or `%c` in what the game wrote is shown as
written. A client is told 40 a frame and 300 a second at most; the rest are counted and one warning says how many (once a second). An error that raised
inside an event handler is the page's own console entry (`HtmlConsole`) and is not told twice. The editor's own debugger still gets the output as it
always did.


#### Changing things in the console (task 670)

- **Statements.** `cdp_evaluate_expression()` parses the text as an `Expression` first, exactly as before. When it does not parse (and the request
  is not a preview) the text is statements: `cdp_snippet_run()` (`cdp_snippet.cpp`) makes a small script, `extends RefCounted` with the console's
  names as members (`view`, `model`, `tree`, `root`, `scene`, `document`, `_last`, `_0`..`_4`, the console's variables, the frame's names) and the
  input as the body of `_run()`, validates it with the GDScript language's editor interface (`ScriptLanguage::get_editor_language()->validate()`, so
  the error has a message and a line and nothing reaches the engine log), compiles it through `ClassDB::instantiate("GDScript")` (so the module
  needs no dependency on `modules/gdscript`), sets the members, calls `_run()` and reads the members back. The shorthands are rewritten outside
  strings and comments (`$0` to `_0`, `$_`, `$('x')` to `_q('x')`, `$$('x')` to `_qa('x')`). The value of the answer: when the last line is an
  expression (tried as `return <line>`, kept if it validates) its value; when it is an assignment to a plain path (`model.gold += 5`) the value
  read from that path afterwards, as a browser answers an assignment; else `undefined`. At most 400 lines.
- **Console variables.** `var x = 3` at column 0 becomes a member and an assignment; the names are kept in `CdpEvalState::vars` (100 at most, per
  client) and are read by `CdpScope::_get()` too, so `x * 2` is an Expression. Later inputs have them as members and what they assign stays.
- **Errors.** A compile error is a `SyntaxError` with the line (and "(line N)" in the text for more than one line; `exceptionDetails.lineNumber`).
  A script error of the run is raised through the engine's error handler, which cannot return it: `CdpErrorCapture` (`cdp_output.h`) collects
  script errors of the main thread while the input runs, and the game's own error handler leaves those out, so the red answer is the only place
  they appear. Errors that are not a script's (a `push_error()` inside) stay in the output. `NoErrorBreaks` keeps Godot's debugger from stopping at
  generated code.
- **`await`.** A coroutine's first call returns a `GDScriptFunctionState`; the answer is then deferred (`CdpResponse::deferred`,
  `CdpSession::send_response()` with the message id taken by `get_current_id()`). `CdpAwait` connects `completed`, keeps the script object and the
  state alive, and answers when it fires; `cdp_evaluate_tick()` (once a frame, from the console's delivery) gives up after
  `CdpEvalState::await_seconds` (10) with an error. Eight at most per client; they are freed with the session. An error raised after the wait
  goes to the game's output, as the capture ended when the input first returned.
- **The prompt.** `Runtime.compileScript` answers a `SyntaxError: Unexpected end of input` exception when the text is not an Expression and
  `cdp_snippet_incomplete()` says it is cut short (an open bracket or string, a last line that ends with an operator, `,`, `.`, `\`, `and`/`or`/...,
  or the `:` of a block): the frontend then adds a line on Enter instead of running it. Everything else answers success, so a wrong line runs and
  shows its own error.
- **Editing in place.** `Held` also has `parent` (the id of the held list or object a value was a row of) beside `owner` and `key`;
  `getProperties` fills them. `Runtime.callFunctionOn` recognises the one function `function(a, b) { this[a] = b; }` (whitespace ignored): the
  held value is the object, the first argument the name, the second a value (`{value}`, `{unserializableValue}` or `{objectId}` of a held value).
  `_assign()` sets a property of an Object (read-only and unknown names are errors), an entry of a Dictionary (an existing key by its row name,
  else a new String key) or of an Array, an index of a Packed array or a part of a built-in value; for the last two the changed copy is written
  back through `owner` / `parent`, recursively. `_convert()`: a whole float to an `int`, an int to a `float`, a string to a name, a path or a
  colour; nothing else is guessed. Any other function answers the red "does not run JavaScript functions" error. After a write the page is told
  (`notify_changed()`), and so is it after an Enter that ran a statement or an Expression with a call.
- **Completion.** `getProperties` with `ownProperties: false` and `nonIndexedPropertiesOnly: true` (the frontend's completion; the other calls
  do not have `ownProperties: false`) adds the methods as function rows: an Object's (`get_method_list()`), a built-in type's
  (`Variant::get_builtin_method_list()`), the engine's utility functions (`print`, `str`, ...) for `globalThis`. Names that begin with `_` are left
  out. Opening an object does not list them.
- **The paused frame.** When `ScriptDebugger::get_break_language()` is set, `CdpScope` reads the top frame's members and locals
  (`debug_get_stack_level_members/locals(0)`), which are names in Expressions and members of statements. After a statement the members that
  changed are written to the frame's `ScriptInstance`; a local is a copy and is not written.
- **Not done.** Defining a `func` or a `class` in the console (the body is a function), a timeout for an endless loop (GDScript cannot be
  interrupted), `Debugger` breakpoints and stepping (phase 3).

Tests: `[HtmlUI][DevTools][Console]` in `tests/test_html_ui_devtools_console.h` and the console block and the breakpoint block of `game_test.mjs`.

### Sources debugging of the game's GDScript (task 671, phase 3)

Chrome's Sources panel debugs the GDScript of a game run from the editor. The design is the board document `devtools-live-console-2026-12-23`,
"Phase 3". Code: `editor/cdp/cdp_debugger.{h,cpp}` (`CdpGameDebugger`, owned by `HtmlUICdp`, made when a client first sends a Debugger message),
the frame evaluation in `cdp_evaluate.cpp`, the conditions in the game (`cdp_set_breakpoint_conditions`, `game_devtools.cpp`), and one hook in
`core/debugger/script_debugger.h`.

- **The editor is the debugger.** `Debugger.*` of a game's page is answered in the editor from `EditorDebuggerNode` and the `ScriptEditorDebugger` of the
  game's tab (the session number of a game is its tab's index), so a stop, a step and a breakpoint are the same ones in Godot's Debugger panel and in
  Chrome, and a Continue pressed in Godot shows in Chrome. Every `.gd` and `.gdb` file of the project is a `Debugger.scriptParsed` (id
  `gd:res://x.gd`, url `file://<absolute path>`, so Sources files them under the project's folders); a message the class does not take goes to the game.
- **Several games.** A stop is per game (`Stop`: frames, serial, reason), each client belongs to the game of its page, and a step or resume acts on that
  game only. A breakpoint is Godot's, so it is set in every game; the stop is told to the clients of the game that hit it.
- **Breakpoints belong to the DevTools that set them.** Each `setBreakpointByUrl` has an id of its own (the frontend asks again for a moved line and
  removes the first request: the line stays set until the last id on it goes). When a client closes, its breakpoints are taken back from Godot unless
  Godot had the line before (a click in the script editor's gutter): `godot_had` is checked at set time with `EditorDebuggerNode::has_breakpoint()`.
  A DevTools breakpoint is also shown in the gutter of Godot's script editor (the signal `breakpoint_set_in_tree`, which keeps it for a script that is
  not open).
- **Where a breakpoint can be.** The lines of the statements as the GDScript parser (`GDScriptParser`, with `MODULE_GDSCRIPT_ENABLED`) and the
  compiler's line markers see them (`CdpGameDebugger::statement_lines()`): the statements of function bodies and of the branches of `if`, `elif`,
  `for`, `while` and `match`, the first value of a member, inline setters and getters, and the lines inside a statement that holds a lambda. An `else:`,
  a comment, a header or the continuation of a multi-line value is not a place, and a click there moves to the next statement (ten lines at most). A script
  that does not parse falls back to a guess from the text. Cached by the md5 of the text.
- **Variables are read in the game.** The game is stopped in its debug loop and answers its page's DevTools messages there. The scopes of a frame
  (`godot-scope:<serial>:<frame>:<scope>`; locals, members as "closure", globals) are objects the console lists (`cdp_evaluate_frame_scope`), so an
  object, an array, a Vector2 or an autoload opens in the Scope pane as in the console, and a member can be edited. `this` of a frame is asked with the
  private method `Godot.frameThis` (editor questions to the game have ids from `1 << 40` and their answers are swallowed). `Debugger.evaluateOnCallFrame`
  is `Runtime.evaluate` with `godotFrame` (the Console and the Watch pane use the selected frame), `Debugger.setVariableValue` is
  `Godot.setFrameVariable` (a member is written; a local or a global is refused with the reason, since Godot keeps them on the stack). When the game runs
  again the objects of the stop are released.
- **Pause on exceptions** is Godot's "ignore error breaks" switch: `none` ignores errors, any other state stops at them (Godot reports only errors nothing
  caught). The state a frontend sends when it attaches changes nothing (it is not a choice), and Godot's own setting is given back when the DevTools that
  changed it closes. A stop at an error is `reason: "exception"` with the error's words as `data.description`.
- **Conditions and logpoints.** `condition` of `setBreakpointByUrl` is a Godot `Expression` over the frame's locals, members and the autoloads (the
  frontend adds a `//# sourceURL=` line, which is cut off), and a logpoint arrives as `/** DEVTOOLS_LOGPOINT */ console.log(a, b)`. Godot's breakpoint
  table has no conditions, so the editor sends the games a table (`html_ui:cdp_breakpoints`) of the lines that have no plain breakpoint, and
  `ScriptDebugger::set_breakpoint_filter()` lets the game ask before a breakpoint stops (a pointer test on a line that has a breakpoint, nothing
  otherwise): a true condition stops, a condition that cannot be evaluated stops and says why in the console, a logpoint writes its message to the
  console with the script and line and never stops, and with breakpoints deactivated neither is evaluated.
- **Two traps.** The `Debugger.pause` the frontend sends while it attaches (between `Page.waitForDebugger` and `Runtime.runIfWaitingForDebugger`)
  must be ignored, or every game stops when DevTools opens. Two editors on one machine share the debugger port 6007, so a test editor sets its own
  `network/debug/remote_port` (the cdp_test plugin uses the listener's port plus 7; `cdp_test` itself uses plus 1).
- **What cannot be done from the server.** The hover popover only works where the file parses as JavaScript: the frontend finds the hovered name in the
  syntax tree of the file parsed with the mime of its url (`.gd` is JavaScript to it), so an identifier inside a `func name(n: int) -> int:` body sits
  under a parse error and gets no popover (class-level `var x := ...` lines and a selected name do). The colours are the JavaScript mode's for the same
  reason. Godot reports no await stack, so there is none. Serving the files under another url would change the names Sources shows.
- Tests: `tests/cdp_devtools/debugger_test.mjs` (real editor, real game, raw CDP; `project/addons/cdp_test/plugin.gd` has commands to set a breakpoint in
  Godot's own gutter and to list the gutters and the Breakpoints lists), `debugger_multi_test.mjs` (Run Instances with two games, `run.sh` writes the
  metadata), and `[HtmlUI][DevTools][Debugger]` (`tests/test_html_ui_devtools_debugger.h`, the statement lines).

## Selecting page text by touch (task 520)

`HtmlView.touch_text_selection` (default: project setting `html_ui/gestures/touch_text_selection`, off) lets a long press select the
word under the finger. Until it, nothing in the view selected page text at all (only form fields select, in `FormControls`), so
there was no mouse selection to reuse: `HtmlUI::TouchSelection` (`view/html_view_touch_selection.{h,cpp}`) is the page-text model,
and the mouse selection (task 638, below) uses it. It is a friend of `HtmlView`, owned as `touch_selection`, and called from five places:
`Pointers::_long_press()` (begin), `HtmlView::_touch_event()` (a touch on a handle or the bar), `HtmlView::gui_input()` (the mouse
events Godot makes of such a touch), `HtmlView::_frame()` (`tick()`) and `_update_once()` (`get_highlights()` for the painter).

- **Model.** A selection is two `Endpoint`s, a text node (with its generation) and an offset into the processed text of its `BOX_TEXT`,
  the unit find in page and `html_ui_text_range_rects()` use. `_runs()` walks the DOM in document order for the texts that have a
  laid-out box (not inside `script`, `style`, `textarea`, `select`, `button`, `input`, `svg`, `canvas`, media, `display: none`,
  `content-visibility: hidden` or `user-select: none`) and is cached on the DOM content version, the layout counters and the style
  stamp. A run knows its block container: copying puts the text of two blocks on two lines, and white space the layout dropped at
  the end of a line between inline elements (`space_before`) is copied as the space it is. A selection whose node is gone, or whose
  text became shorter than its offset, is over (the next tick clears it).
- **Hit testing** (`_hit()`) is by the fragments of the text boxes, in view coordinates through `_visual_quad_of()` of the text's
  element, and `shaped_text_hit_test_position()` for the caret offset. A long press must land on a fragment (4 px of slack) and the
  element under the finger (`_node_at()`) must be the text's own or inside it, so a modal over the text is not selected through. Text under
  a transform other than scrolling is not hit by a press; a drag takes the nearest fragment (by line, then by x) and does work there.
  The word is the range of `TextServer::string_get_word_breaks()` around the offset.
- **What the page sees.** The long press fires `-godot-long-press` first, cancelable: `preventDefault()` keeps the page's long press and
  selects nothing. A draggable element's pick-up (`DragDrop::touch_hold()`) goes before the selection too. A press on a link
  (`a[href]`), `summary` or `[draggable]` is left to the existing long press (contextmenu). When text is selected there is no
  `contextmenu`, no click (the mouse press, when Godot emulated one, is un-pressed by clearing `pressed_target[0]`), and the pointer
  is cancelled (`Pointers::cancel_pointer()`: `pointercancel`, no `pointerup`). Chrome fires `contextmenu` and `selectionchange` on
  Android; a game has no use for either, and `-godot-long-press` already says it happened. No event announces the selection: ask
  `get_selected_text()`.
- **Fields have a menu of their own (task 633).** Text selected by touch leaves fields alone (above); a long press on an `<input>` or `<textarea>`
  fires `contextmenu` as before, and its default action (`FormControls::context_menu_show()`, `view/form_context_menu.cpp`) opens the field's
  context menu as a `touch` bar of what can be done (Paste on an empty field), whether or not `touch_text_selection` is on. The same default action
  follows a right click (`mouse`), the Menu key and Shift+F10 (`keyboard`) and pad Y (`gamepad`). The menu is a part of the field in the top layer
  (`-godot-pe-context-menu`, rows `-godot-pe-context-item`, `-godot-pe-context-separator`, kept out of the sync of the field's own parts like
  the validation bubble), made when it opens and gone when it closes; state in `HtmlView::Rare::context_menu`. A web paste waits for the
  asynchronous clipboard (`_paste_poll()`).
- **Fingers.** `touch_input()` runs before the scrollbar and the pointers: a press on a handle (a 48 px square around its circle,
  nearest wins) or on the bar is consumed, so the page sees no pointer event and nothing scrolls; the emulated mouse press that comes
  before the touch (Godot sends it first) is judged by position in `swallows_mouse()`, and its motion and release are swallowed with it.
  The finger of the long press keeps extending the selection (`DRAG_CONTINUE`): its drags are the selection's, its release goes on to
  the gesture code (the long press was done, so no tap, no swipe). A press elsewhere is remembered and ends the selection if it lifts
  as a tap (inside the slop and shorter than the long press time); the tap itself goes on to the page. A second finger ends the extension.
- **Handles.** Dragging keeps `anchor` (the end that stays) and `focus` (the end under the finger). The finger holds the handle where it
  hangs, under the line, so the dragged text point is the finger less the grab offset. Inside the word the press began on the focus
  moves by character; anywhere else it snaps to the word boundary on the far side of the anchor (the end of the word under the finger
  when after the anchor, its start when before), as Android does. Selecting all, or an anchor that is not on the first word, always snaps.
  Near the edge of the container the focus is in (`html_ui/drag/autoscroll_edge` and `autoscroll_speed`, found by
  `_find_scroll_box()`), `tick()` scrolls it through `_scroll_box_by()` and drags again, so the finger stays on the new text.
- **Painting.** The highlight is `DisplayListContext::selection`, a `FindHighlights` painted like a find match behind the text
  (`::selection { background-color }` of the text's element, else `SELECTION_COLOR`; the text colour is not changed). Like find it turns
  the culling and the paint cache off while it exists. The handles and the bar are drawn by `TouchSelection::_draw()` on a canvas item
  (`overlay`, top z) over the page, only redrawn when their geometry or state changes. The bar is Copy and Select All
  (`atr(ETR(...))`), 44 px high, above the first selected line or below the last when there is no room, hidden while a finger drags.
  Copy writes `clipboard_write()` (shared with the form fields) and ends the selection.
- **Off.** With the option off `touch_input()`, `swallows_mouse()` and `begin_from_long_press()` return at once and `ctx.selection` is
  null, so the gesture, pointer and paint paths are those of before (the whole `[HtmlUI]` suite is the proof).
- Tests: `tests/test_html_ui_touch_selection.h`, each proven to fail without its code (a temporary `TS_MUTATE` switch per branch).
  The device kit's step 10 (`tests/html_ui_device_checks`) is the hand check on a phone.

## Selecting page text with the mouse (task 638)

`HtmlView.mouse_text_selection` (default: project setting `html_ui/gestures/mouse_text_selection`, off) makes a press and a drag on page text select
it, with the model, hit test, copy and highlight of `TouchSelection`. **Why it is off:** a game's interface is mostly not text to read. A press and a
drag on a label, a panel or a HUD means a button, a slider or something to pick up, and a highlight there is a bug, so a view says it is a document,
a log or a chat. (Touch has its own option for the same reason.) With the option off every entry point returns at once and nothing is made
(`Rare` is not, and `ctx.selection` stays null).

- **Entry points.** `HtmlView::_mouse_button()` calls `mouse_press()` after the page has had `pointerdown` and `mousedown` and neither was cancelled (a
  cancelled press selects nothing, as in a browser), only for a real mouse (an emulated one is a finger: the touch path has it); `_mouse_motion()`
  calls `mouse_motion()` after `mousemove`; the release calls `mouse_release()`; `_key_event()` calls `copy_key()` after a focused text field has had its
  chance (Ctrl+C or Cmd+C with text selected writes `get_text()` with `clipboard_write()`). The page's mouse events are raised as ever: `click` also
  follows a drag, as in a browser.
- **Press.** `_hit()` without `p_nearest` (a fragment of a text, 4 px of slack, and the element under the pointer is the text's own or inside it)
  decides whether it is on text. A link, a `summary` or a `[draggable]` element is left to its own press (the press ends a selection). A press that is
  not on text ends the selection unless Shift is held. A press counts clicks by `MULTI_CLICK_TIME` (0.5 s) and `MULTI_CLICK_DISTANCE` (4 px), up to
  three: one makes `DRAG_MOUSE_PENDING` (nothing is selected until the pointer is `MOUSE_DRAG_SLOP`, 3 px, away, so a click selects nothing), two select
  the word (`_word_at()`), three the block: every run on either side with the same block container (`_block_at()`), the text of a paragraph or list
  item. Shift+click with a selection keeps `anchor` and moves `focus` to the click by character.
- **Drag.** `granularity` (`BY_CHAR`, `BY_WORD`, `BY_BLOCK`) is what the press began with, and the press's own unit is kept in `word_lo` and `word_hi`: the
  pointer's position (nearest fragment, as for a handle) is turned into the unit under it (`_range_at()`), and the selection is that unit joined to
  the origin unit, the far end of the origin staying (`_apply_mouse_target()`). So a word drag selects whole words both ends, a block drag whole blocks.
  Near the edge of a scroll container `_autoscroll()` and `tick()` scroll it as they do for a handle (`finger` is the pointer).
- **user-select.** `_runs()` no longer stops at an element with `user-select: none`: it skips the texts whose own parent's computed value is `none`, so a
  child that says `text` is selectable again (`user-select` is inherited, so `none` reaches the children that say nothing). `all` (`_all_extent()`):
  the outermost element with `all` around the position; a click on it selects its whole text, and a drag that reaches into it takes all of it
  (`_range_at()` widens the unit to it). `contain` is `text`. This holds for the touch path too.
- **No handles, no bar.** `by_mouse` is true for a selection the mouse made (and for `select_all()` on a view that has the mouse option and not the touch one,
  where there is no finger for them): `_geometry()` returns before it places them, so `_draw()` draws nothing, `touch_input()` finds nothing to take
  and the highlight is the whole of it. A selection ends (`tick()`) when the option for the way it was made is turned off.
- **Not done:** the I-beam over text (a page gives its body text `cursor: text`: the hit test is not cheap enough for `get_cursor_shape()`, which runs on
  every pointer move), Ctrl+A, selection across iframes, and a selection that follows a text edited under it (the touch rule: it ends).
- Tests: `tests/test_html_ui_mouse_selection.h`.

## Scroll anchoring and following the end (task 638)

`overflow-anchor` (`auto`, the default; `none`) and `-godot-scroll-follow` (`none`; `end`) are `ComputedStyle::overflow_anchor` and `scroll_follow`;
`HtmlView::_scroll_keep_arm()`, `_scroll_keep()` and `_scroll_pick_anchor()` (`view/html_view_scroll_keep.{h,cpp}`) are all of it. Both move a
container's scroll offset (`scroll_positions`, or `document_scroll` for the page) inside `_apply_scroll_offsets()`, before the clamp, and both are
vertical only.

- **Following.** A container with `scroll_follow` (or the page: the root's or the body's) keeps a `ScrollFollowState` in `Rare::scroll_follow` (made by the first
  pass that sees the property; dropped when it goes). `pinned` starts true; each pass compares the stored offset with `last_set` (what the previous pass
  left): a different one was set by the user, the bar, a script or a gesture, and `pinned` becomes `offset >= last_max - 1`, so scrolling to the end
  pins again. A pinned container is set to `_max_scroll().y`. `scroll_follow` changes are a `LAYOUT` style difference, so setting it runs a pass.
- **Anchoring.** Before the first `_layout_main()` of an update (`_update_once()`), `_scroll_keep_arm()` notes for each scrolled container (offset past
  0.5 px, `overflow-anchor: auto`, not pinned) the box it keeps still in `HtmlView::scroll_anchors` (`ScrollAnchor`: node, generation, and the box's top in
  the container's content). An anchor is kept while it still intersects the view, so on a log of 5,000 lines the arming is one box; when there is
  none, `_scroll_pick_anchor()` takes the first box in view among the children (skipping text, inline boxes, boxes with `overflow-anchor: none`,
  out of flow and positioned ones) and descends into one that is only partly in view (not into scroll containers, transformed boxes, lines of text, or
  skipped content), as Chrome does. After the layout the offset moves by how far the top of the anchor moved. A container at its start is not anchored.
- **The `scroll` event** is raised for a container the layout moved, once the update is over (`_fire_layout_scrolls()`, after `updating = false`): the
  handlers may change the page. A pass that left the offset where it was raises none.
- **Not done:** the horizontal axis, anchoring that is suppressed by changes to `top`/`left`/`transform` (Chrome's suppression triggers), and following `start`.

## insert_adjacent_html (task 638)

`HtmlElement.insert_adjacent_html(position, html)` (`beforebegin`, `afterbegin`, `beforeend`, `afterend`, in any case) parses `html` with
`html_parse_fragment()` using the element the fragment goes into as the context (so a `<tr>` works in a `<tbody>`), puts the nodes at the place with
`Dom::append_child()` or `Dom::insert_before()` (public siblings: internal parts of the page are not counted) and calls `note_node_changed()`, component
expansion and the binding scan **on the new nodes only**. `set_inner_html()` scans the whole parent after it (it rebuilds the parent), and that is the
point: a log line costs what the fragment costs. `tests/test_html_ui_scroll_keep.h` holds the counts (`[Scale][Guard][ScrollKeep]`: a log of 250 and of
5,000 lines, appended to one line, followed, anchored and at the top).

## GPU side of painting (tasks 715, 716, 717)

Counts first (`CanvasPainter::Stats`, the shader text, the engine's verbose log), speed-ups after; `tests/test_html_ui_gpu_paint.h` holds the counts and `tests/gpu_paint/run.sh` the pictures (each speed-up off and on, and the build before).

**Draw calls (715).** The engine starts a draw call at every change of texture inside a canvas item (`renderer_canvas_render_rd.cpp`: texture, MSDF, LCD), and a run's ops are recorded in paint order, so a list of rows with a background, a text and an icon each switched three times a row. `_plan_run()` (once for each run recorded; the order is kept in `Node::run_order` for `_rewrite_rows()`, empty when it is paint order) puts each op in the latest batch of its texture (`_plan_key()`: the data texture for boxes, shadows and gradients; the font and size of the first glyph for a text; the picture's texture for an image) unless an op that is drawn after that batch and was painted before this one overlaps it (the ink rectangles: the quad a box or shadow draws, the line box widened by the glyphs' reach for a text, the rectangle of an image). An op that cannot be bounded (a stylebox, a text with a stroke, an effect or a vertical flow) stays behind everything painted before it. `Stats::run_batches` is the draw calls the commands of the recorded runs make; `run_batches_paint_order` what they would make in paint order. `GODOT_HTML_UI_ORDER=0` (or `set_order_by_texture(false)`) turns it off. With the image atlas on, its pictures share one texture, so the icons of a run are one batch; it is off by default, as on the measured list it moved no draw call.

**Pixels (716).** An outer box-shadow is the frame around `_shadow_hole()` (the box less the curves of its corners and four pixels: where its own coverage is 1 and the shadow's alpha exactly 0), up to four quads of the one row (`Stats::shadow_quad_area`: 161,397 px2 for the test page against 55,688); the hash of a shadow's commands includes the radii for that reason. A shadow's eight slots are read once per vertex into flat varyings (`v_b0` to `v_b4` as the box has them, `v_s5` to `v_s7`), so a shadow's pixel fetches nothing (33 texels before); `stop_pos()` reads one float, not four to take one; a border's style one float and a gradient's `under` and `per` what they use. `GODOT_HTML_UI_SHADOW_RING=0` turns the frame off. Not done: an RGBA32F data texture (one fetch for a slot), which needs `texture_2d_update_rows()` widened and a check that the web driver binds a float texture to a `sampler2D` with `texelFetch`; the lighter blur kernel (PNT-9) changes the blur's profile.

**Copies of the render target (717).** A backdrop-filter or blend layer asks the engine for a copy of the target behind it (`canvas_item_set_copy_to_backbuffer`); `_set_copy_rect()` gives the element's rectangle grown by the blur's reach (6 + 6 sigma, at most 406 px, plus the drop-shadow offsets) instead of an empty rectangle (the whole target). The engine used `copy_back_buffer->rect` as pixels, though the cull makes `screen_rect` (the rectangle through the item's transform and the canvas', cut to the clip): `renderer_canvas_render_rd.cpp` now rounds that outwards. A later item that reads the screen texture takes the copy only when it lies inside the rectangle copied (`screen_texture_region`), else it asks for the whole target as before. `GODOT_HTML_UI_COPY_RECT=0` asks for the whole target again; `get_backdrop_copies()` counts the copies of each kind; the engine's verbose log has a `Back buffer copies: N, P pixels` line for each frame that copied. An empty `PUSH_CLIP`/`POP_CLIP` pair inside a chunk (an `<img>` leaves one after its picture) no longer makes the chunk unbucketable, which is what let the chunks of a list share a run at all. A bucket is at most eight chunks and 32 ops, so the grouping reaches that far. Not done: PNT-4 (a rounded clip in the fragment shader), PNT-7 (a quiet blend or isolation layer rendered once) and PNT-16 (a colour-only filter folded into the colours).

## Tabs, splitters and menus (task 634)

`view/html_view_widgets.{h,cpp}` (`HtmlUI::Widgets`, a friend of `HtmlView`) gives three compound widgets as behaviour of ARIA roles, so plain HTML works with no script. It is a set of hooks, called from the view's input handlers at the points a form control's are; each one reads the role of the node it was given and does nothing for a page without these roles. What it keeps is in `HtmlView::Rare` (`rare->widgets`: a splitter drag or grab, the menu type-ahead buffer, a collapsed splitter's old size); everything else is in the DOM (`aria-selected`, `tabindex`, `hidden`, `aria-checked`, `aria-valuenow`, the open popovers).
- **Tabs.** `role=tablist` with `role=tab` and `role=tabpanel` (joined by `aria-controls`, `aria-labelledby` or position). `key_down` / `pad_step` (arrows, Home, End), `pad_shoulder` (the shoulder buttons, which `_nav_step` offers before the page scroll), Ctrl+PageUp and PageDown (`key_down`), and `click` (the default action of a click on a tab). `change` is fired on the tab list before anything is applied; a prevented one stops the change. `sync_document` puts a list with no `aria-selected` tab on its first at load (run after the components are expanded, before the first style pass, so the first frame is right).
- **Splitter.** A focusable `role=separator` between flex children, not a `<ui-split>` element: the ARIA "window splitter" already names every part of it (the role, `aria-controls`, `aria-valuenow/min/max`, `aria-orientation`), a custom element would have to be registered, would hide the flex container from the page's own CSS and could not be written as plain HTML a screen reader understands, and the pane sizes stay ordinary CSS (the engine only writes an inline `flex: 0 1 <percent>` on the primary pane, so `min-width`, `max-width`, `box-sizing` and the other pane's `flex: 1` are the page's). The mouse path (`mouse_press` / `mouse_motion` / `mouse_release`) also serves a touch while Godot makes mouse events of touches; `touch_input` takes the finger itself when it does not. The pad grabs the splitter with accept (`pad_accept`), cancel or a focus change lets it go.
- **Menus.** `role=menubar`, `role=menu`, `menuitem`, `menuitemcheckbox`, `menuitemradio`, on the popover path: an item with `popovertarget` opens the `role=menu` popover it names (`popover_shown` focuses its first item, `popover_opening` marks a submenu `data-godot-submenu` before it is placed, and `style/ua_stylesheet.css` places a menu below its invoker and a submenu beside it with the implicit anchor), `close_menus` closes the chain on a choice, `tab_pressed` on Tab, and `hover` follows the pointer while any popover is open. Escape and pad B are the popovers' own cancel (one level, the focus back to the item that opened it).

## sibling-index(), interpolate-size, calc-size() and field-sizing (task 639)

- **sibling-index() and sibling-count()** (`style/css_var.cpp`, `style/style_engine.cpp`): replaced by a number token where a value is made for an
  element, in the pass of `var()` (`VarLookup::tree`, `DomTreeCounts`, memoised per parent so a list of n costs O(n)). Custom properties keep the
  function as written. `width: sibling-index()` is invalid at parse time (the check uses the number 1). `SiblingReads` has `LATER` for the place
  and `COUNT` for the count: `Dom::_mark_siblings_for_change()` restyles the elements after a change, or every item of the parent for the count.
- **calc-size()** (`style/css_value_parse.cpp`): a keyword basis keeps the keyword as `Length::kind` and the sum in `Length::calc` (with
  `CalcNode::OP_SIZE` leaves); a length or `any` basis is reduced at parse time. `LayoutEngine::apply_calc_size()` works it out where the layout
  has the size the keyword gave; every other reader of a `Length` sees the keyword alone.
- **interpolate-size** (`style/style_animation.cpp`, `lerp_size_keywords()`): decided by the element's own style, not by the keyframes, which only
  hold what they declare.
- **field-sizing: content**: sized where the intrinsic size of the control is made (`layout/box_tree.cpp`, `layout_replaced_impl()` for a wrapped
  textarea), and for a select by hiding the sizer part (`FormControls::fit_parts()`). Typing marks the field for layout.

## Drawing inside an element (task 641)

`HtmlElement::on_draw(callable)` and `queue_redraw()` (`view/html_element.cpp`) give an element a script callback that draws with `CanvasItem`'s calls.
It is the part of a Control's `_draw()` that a `<godot-slot>` cannot give: the drawing is in the page's own z-order and clips.

- **The callback rides on a StyleBox.** `paint/element_draw.{h,cpp}`: `HtmlElementDraw` is a `StyleBox` (internal class) that holds the Callable, and
  `HtmlView::element_draws` (`NodeId` to box, with the element's generation) holds the boxes. `build_display_list()` (`DisplayListContext::element_draws`)
  emits a `PAINT_STYLEBOX` op for the element's box, after the `-godot-stylebox` op if there is one and before the inset shadows and the border, so it is over
  the background, under the border, the text and the children, and everything the stylebox op already does (chunks, clips, layers, ambient clip coverage
  on the run, the watch of the view) applies with no new op type. A box with an element draw never takes the one-op fast path of background and border.
  An element that clips (`clips()`) emits the op inside its own clip instead (`emit_element_draw_in_clip()`, after the `PAINT_PUSH_CLIP` and before the
  scroll layer and the children), so a rounded `overflow: hidden` cuts its own drawing and a scrolled container's drawing does not scroll.
- **When it is called.** `CanvasPainter::_draw_stylebox()` calls `StyleBox::draw(run, rect)`; `HtmlElementDraw::draw()` hands the callback an
  `HtmlDrawContext` (`RefCounted`, one per box, live only inside the call) on the painter's run item, and sets the draw transform to the border box's corner,
  so the origin of the script's drawing is that corner. It puts the transform back to identity after the call. A call on the context outside the callback
  errors. The draw is skipped when the painter asks with no item (`rows_only`), for an empty rectangle and for an element whose generation changed.
- **When it is called again.** `queue_redraw()` raises `HtmlElementDraw::serial` and marks the node `DIRTY_PAINT` (the chunk of its boxes is painted again, nothing
  else: the same path as `set_shader_parameter()`; an in-flow block has no chunk of its own, so the chunk that owns it is built again, and the painter
  records the neighbours of its bucket with it). The serial is part of `_hash_op_compute()` of the op and of the digest `_draw_stylebox()` records, so the
  painter does not take the new picture for the old one. `on_draw()` itself raises it too (a new callback), and an empty Callable erases the entry.
- **Pool.** `element_draws` is a REFUSED member of `HtmlView` (rule SHEETS of `get_pool_refusal()`): the Callable belongs to the script that set it.
- **Tests.** `tests/test_html_ui_element_draw.h` (op order, calls, queue_redraw, taking it away, pool); `tests/pixel/on_draw_run.sh` runs
  `on_draw_check.gd` on forward_plus, mobile and gl_compatibility (z-order, rounded clip, opacity, rotation, children, queue_redraw).

## The two long layout functions, in steps (task 620)

`FlowCtx::layout_inline()` (2,340 lines with fourteen lambdas) and `LayoutEngine::layout_incremental()` (1,400) were each one function. Both are now a small struct of state with a member function per stage, the statements unchanged (parity dumps of all 709 fixtures byte for byte the same as before, media A/B of the layout rows no slower).

**`InlineRun`** (`layout/inline_layout.cpp`). `FlowCtx::layout_inline()` keeps the keep-paragraph test and the build of the paragraph, then makes an `InlineRun` and calls `begin_paragraph()`, `lay_out_lines()` and `settle_results()`. The members are the state (the paragraph's first, then the line being laid out); `lay_out_line()` is the order of the steps of a line: `find_line_break()` (floats, balanced and pretty breaks), `rebuild_for_first_line()`, `begin_line()`, `cut_line_pieces()`, `hang_soft_hyphen()`, `repeat_cloned_edges()` (box-decoration-break: clone), `apply_text_overflow()` (`cut_logical()`, `cut_visual_ltr()`, `cut_visual_rtl()`, `reorder_pieces()` for bidi), `shrink_for_ruby_overhang()`, `align_line()`, `justify_line()`, `position_pieces()`, `measure_line()` (`begin_vertical_metrics()`, `measure_ruby_levels()`, `measure_text_piece()`, `measure_atomic_piece()`, `settle_line_extent()`, `settle_annotation_overflow()`, `settle_line_box()`), `place_pieces()` (`place_text_piece()` and one function for each other kind of piece, `emit_inline_fragments()`), `emit_first_line_background()`, `record_line()` and `clear_past_floats()`. After the last line `store_results()` writes the lines and union rectangles on the boxes and `record_paragraph_keep()` makes the note `keep_paragraph()` reads. A step reads what an earlier step left in the members, so a new feature of a line goes into the step it belongs to and a member it needs; the per-line members are written by the step that starts them (their old declarations became assignments there).

**`IncrementalRun`** (`layout/layout_engine.cpp`, a friend of `LayoutEngine`). `layout_incremental()` makes one and calls `run()`: `check_entry()`, `patch_in_place()` (step 0), `check_page_gates()`, then with the page attached `plan_owners()` (step 1), `order_for_counters()`, `drop_nested_owners()`, `find_regions()` (step 2), `check_held_by_regions()`, `rebuild_owners()` (step 3: `rebuild_owner()`, `rebuild_all_children()`, `rebuild_changed_children()`), `check_fresh_boxes()`, `settle_frames()`, `lay_out_soft_regions()` (step 4a), `lay_out_regions()` (step 4: `collect_region_cbs()`, `drop_covered_layouts()`, `file_positioned_children()`, `lay_out_region_roots()`), `lay_out_full_page()` (step 5) and `finish_layout()`. A step returns `INC_CONTINUE`, `INC_DONE` (the layout is finished: a partial one, or nothing to do) or `INC_FULL` through `bail(reason)`.

**Why a layout is full: `IncrementalBail`.** Every place that gave up the partial path now says why: `LayoutTree::incremental_bails[reason]` counts each reason (`INCREMENTAL_BAIL_COLLAPSED_TABLES`, `_SPLIT_GROUPS`, `_COUNTERS`, `_NO_OWNER`, `_FRAME_CHANGED`, ...; the enum in `layout_tree.h` says what each one is). The counters are never reset by `clear()`; read them with `view->get_layout_tree().incremental_bails` in a test, or after the dictionary of `get_update_stats()` is given them. A new condition that makes a layout full takes a reason of its own (a new enum value before `INCREMENTAL_BAIL_COUNT`), so a stale-layout bug found later can be traced to the gate that let the change through. Test: `[HtmlUI][Incremental]` in `tests/test_html_ui_incremental_bails.h`; the layout timing A/B is `tests/perf_620/bq_ab.sh`.

## Per-player focus for local co-op and split screen (task 658)

Godot has one focus owner for a viewport; a menu two people share needed a SubViewport each. `HtmlView.set_player_device(player, device)` gives a joypad to a player (1 to 7), and that player gets a focus of its own in the same page. Player 0 is the keyboard, the mouse, touch and every pad nobody holds, and a view with no other player is the code it was before.

- **Swapped, not duplicated** (`view/html_view_players.cpp`): player 0's focus, held directions (`nav_*`), hold-to-confirm, `actions_down` and the keyboard and virtual cursor flags are the view's own members. Another player's are a `PlayerFocus` in `player_focus`; `PlayerScope` swaps them in for as long as that player's input, or a script call for it, runs, and swaps them back (scopes nest). So `_set_focus`, `_spatial_impl`, `_nav_step`, `_on_action`, `_activate`, the hold and the repeat are the one body of code for every player, and `HtmlEvent.player` is `active_player` when the event was made. A swapped-in player has `keyboard_modality = true` (its ring shows, its focus sounds play) and no virtual cursor.
- **Routing**: `HtmlView::input()` takes the events of a pad that belongs to a player (`device_players`, only joypad button and motion events; keys, mouse and touch are player 0's), runs them through `_route_input_actions()` and `_handle_nav_action()` for that player and marks them handled, so it works whether or not the view has Godot's focus. `gui_input()` drops them for player 0 (a Control that is not the player's pad owner sees nothing), and an `HtmlScreenStack` does not route them because `input()` of its screens runs first and handles them. Held directions and holds of the other players tick from `_players_tick()`.
- **State on shared elements**: `STATE_FOCUS`, `STATE_FOCUS_VISIBLE`, `STATE_GAMEPAD` and `STATE_FOCUS_WITHIN` are set per element, so two players' elements are both `:focus` and `:focus-visible`. Leaving an element clears them only if no other player is on it (or inside it, for `:focus-within`). While there is more than one player the view writes `data-focus-player="0 2"` (the players that have the element) and marks the element paint-dirty (the paint cache's focus key knows one node only). The user agent sheet rings players 1 to 7 in a colour of their own, player 0 keeps the one ring.
- **Panels**: `data-player="1 2"` on an element limits the players that may move their focus into it (`_collect_focusable()` through `_player_allows()`); the nearest such ancestor decides, elements outside any panel are everyone's. `<godot-input player="1">` shows the glyphs of that player's pad (`family_for_joypad()`).
- **Not per player** (the first player's): the open `<select>` picker and context menu, the virtual cursor, stick scrolling and scroll comfort, drag and drop, text fields' IME and virtual keyboard, the Godot-level focus (`grab_focus()`), `document.activeElement`. A modal dialog is inert for every player, which loses its focus (`_players_sync_scopes()`).

## Design tokens in, and design tools' exports (task 659)

`editor/tokens_import.{h,cpp}` is the converter (pure text: a sheet and token files in, the new sheet and a list of what changed, was added
and was left out); `editor/tokens_import_dialog.{h,cpp}` is **Project > Tools > Import Design Tokens...**, the Tokens tab's button and the
command `html_ui/import_design_tokens`. It is a tool rather than an import plugin so that the CSS is a file the project owns, reads and
edits, with nothing generated behind the user's back. The write is one undo step through `HtmlUIEditor::write_sheet_text()`.

Rules: aliases stay `var()`; `color.accent` sets the sheet's `--ui-accent` (also after dropping a leading `color-`) and keeps its own name as
an alias of it, because Dev Mode CSS names it that way; `com.figma.codeSyntax.WEB` names the property; a `number` gets `px` only on tokens
with `com.figma.*` extensions (the format has `dimension` for lengths). Token files are untrusted: a value that could end a declaration or a
rule is left out. Exports from Figma-to-code tools are held by the parity fixtures `figma_*` and the pixel fixture `figma_effects`.
