/**************************************************************************/
/*  lang_catalog.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "lang_catalog.h"

#include "core/version.h"

namespace HtmlUI {

static LangBindingKind kind(const char *p_name, const char *p_syntax, const char *p_description, bool p_suffix = false, bool p_optional = false) {
	LangBindingKind k;
	k.name = p_name;
	k.syntax = p_syntax;
	k.description = p_description;
	k.takes_suffix = p_suffix;
	k.suffix_is_optional = p_optional;
	return k;
}

const Vector<LangBindingKind> &LangCatalog::get_binding_kinds() {
	static Vector<LangBindingKind> kinds;
	if (kinds.is_empty()) {
		kinds.push_back(kind("text", "bind:text", "The element's text is the expression's value."));
		kinds.push_back(kind("html", "bind:html", "The element's content is the expression's value, parsed as HTML and sanitised."));
		kinds.push_back(kind("attr", "bind:attr.<name>", "The attribute <name> is the expression's value.", true));
		kinds.push_back(kind("class", "bind:class[.<name>]", "With a name: the class <name> is on the element while the expression is true. Without: the expression's value is added to the class list.", true, true));
		kinds.push_back(kind("style", "bind:style.<property>[.<unit>]", "The inline style <property> is the expression's value, with the unit appended when one is given.", true));
		kinds.push_back(kind("if", "bind:if", "The element is in the page only while the expression is true."));
		kinds.push_back(kind("show", "bind:show", "The element is displayed only while the expression is true."));
		kinds.push_back(kind("for", "bind:for", "Repeats the element for each row: `item in items` or `item, index in items`."));
		kinds.push_back(kind("key", "bind:key", "With bind:for: the expression that tells rows apart, so they keep their state when the list changes."));
		kinds.push_back(kind("move", "bind:move", "With bind:for and bind:key: rows that change place slide there. Takes a duration and an easing: `200ms ease-out`."));
		kinds.push_back(kind("leave", "bind:leave", "With bind:for: a removed row stays this long, with the class `leaving`, out of the layout and dead to input."));
		kinds.push_back(kind("virtual", "bind:virtual", "With bind:for on a <template> in a scroll container: only the rows in view are built. Takes the row height in px: `48px`."));
		kinds.push_back(kind("overscan", "bind:overscan", "With bind:virtual: how many rows are built past each edge of the view (default 4)."));
		kinds.push_back(kind("roll", "bind:roll", "With bind:text or {{ }}: a number in the text counts to its new value. Takes a duration and an easing: `600ms ease-out`."));
		kinds.push_back(kind("value", "bind:value", "Two way: the form control's value follows the expression, and writes back to it."));
		kinds.push_back(kind("checked", "bind:checked", "Two way: the check box or radio button's state follows the expression, and writes back to it."));
	}
	return kinds;
}

bool LangCatalog::is_known_binding(const String &p_name) {
	const int dot = p_name.find_char('.');
	const String head = dot < 0 ? p_name : p_name.substr(0, dot);
	const String rest = dot < 0 ? String() : p_name.substr(dot + 1);
	for (const LangBindingKind &k : get_binding_kinds()) {
		if (k.name != head) {
			continue;
		}
		if (!k.takes_suffix) {
			return dot < 0;
		}
		return k.suffix_is_optional || !rest.is_empty();
	}
	return false;
}

const Vector<String> &LangCatalog::get_event_names() {
	static Vector<String> names;
	if (names.is_empty()) {
		for (const char *n : { "click", "dblclick", "contextmenu", "mousedown", "mouseup", "mousemove", "mouseover", "mouseout", "mouseenter", "mouseleave", "pointerdown", "pointerup", "pointermove", "wheel", "keydown", "keyup", "focus", "blur", "focusin", "focusout", "input", "change", "submit", "scroll", "transitionend", "animationend", "dragstart", "dragend", "dragover", "drop", "action", "holdstart", "holdprogress", "holdcomplete", "holdcancel", "cancel", "close" }) {
			names.push_back(n);
		}
	}
	return names;
}

const Vector<String> &LangCatalog::get_style_binding_units() {
	static Vector<String> units;
	if (units.is_empty()) {
		for (const char *u : { "px", "pct", "em", "rem", "vw", "vh", "s", "ms", "deg" }) {
			units.push_back(u);
		}
	}
	return units;
}

String LangCatalog::get_event_description(const String &p_event) {
	if (p_event == "action") {
		return "An input action was pressed while the element had focus. Name the action after a dot: `on:action.ui_accept=\"_method\"`.";
	}
	if (p_event == "holdstart") {
		return "The player started holding an element that has `-godot-hold-duration` (hold to confirm).";
	}
	if (p_event == "holdprogress") {
		return "The hold goes on. `--hold-progress` runs from 0 to 1 on the element meanwhile.";
	}
	if (p_event == "holdcomplete") {
		return "The hold lasted `-godot-hold-duration`: the action is confirmed.";
	}
	if (p_event == "holdcancel") {
		return "The player let go before the hold was complete.";
	}
	return vformat("Calls the method the value names when the element gets a `%s` event. The method may take the event (`HtmlEvent`) or nothing.", p_event);
}

String LangCatalog::get_docs_url(const String &p_page) {
	return String(GODOT_VERSION_DOCS_URL "/") + p_page;
}

String LangCatalog::get_binding_docs_url() {
	return get_docs_url("classes/class_htmlview.html");
}

String LangCatalog::get_event_docs_url() {
	return get_docs_url("tutorials/ui/html_ui/events_and_input.html");
}

String LangCatalog::get_component_docs_url() {
	return get_docs_url("tutorials/ui/html_ui/components.html");
}

static LangNameDoc doc(const char *p_name, const char *p_description, const String &p_url = String(), bool p_flag = false) {
	LangNameDoc d;
	d.flag = p_flag;
	d.name = p_name;
	d.description = p_description;
	d.doc_url = p_url;
	return d;
}

const Vector<LangElementInfo> &LangCatalog::get_elements() {
	static Vector<LangElementInfo> elements;
	if (elements.is_empty()) {
		LangElementInfo slot;
		slot.name = "godot-slot";
		slot.description = "Reserves a box in the page for a Godot `Control`. Add the Control as a child of the `HtmlView` with the same node name as the slot's `name`; the view sizes it to the slot and moves it with the page.";
		slot.doc_url = get_docs_url("tutorials/ui/html_ui/hosting_nodes.html");
		slot.attributes.push_back(doc("name", "The name of the child Control of the `HtmlView` that fills this slot.", slot.doc_url));
		elements.push_back(slot);

		LangElementInfo input;
		input.name = "godot-input";
		input.description = "Draws the key, mouse button or gamepad button an input action is bound to, on the device the player used last. It follows device changes, remaps and the language.";
		input.doc_url = get_docs_url("tutorials/ui/html_ui/gamepad_and_focus.html");
		input.attributes.push_back(doc("action", "The `InputMap` action to show, such as `ui_accept`.", input.doc_url));
		input.attributes.push_back(doc("device", "Pins the prompt to one device (`keyboard`, `gamepad` or `touch`) instead of the one in use.", input.doc_url));
		input.attributes.push_back(doc("family", "Pins the prompt to one gamepad family (`xbox`, `playstation`, `switch` or `generic`).", input.doc_url));
		input.attributes.push_back(doc("bindings", "`all` shows every binding of the action, not only the first on the device.", input.doc_url));
		elements.push_back(input);

		LangElementInfo lottie;
		lottie.name = "lottie";
		lottie.description = "Plays a Lottie animation (a `.json` file, or a dotLottie `.lottie`). An `<img>` whose `src` ends in `.json` plays one too.";
		lottie.doc_url = get_docs_url("tutorials/ui/html_ui/images_svg_lottie.html");
		lottie.attributes.push_back(doc("src", "The Lottie `.json` file.", lottie.doc_url));
		lottie.attributes.push_back(doc("loop", "Play again from the start when it ends.", lottie.doc_url, true));
		lottie.attributes.push_back(doc("autoplay", "Start playing as soon as it is in the page.", lottie.doc_url, true));
		lottie.attributes.push_back(doc("theme", "The theme of a dotLottie file to show (its manifest's own initial theme when this is left out, `none` for the file's own colours).", lottie.doc_url));
		elements.push_back(lottie);
	}
	return elements;
}

const Vector<LangNameDoc> &LangCatalog::get_global_attributes() {
	static Vector<LangNameDoc> attributes;
	if (attributes.is_empty()) {
		attributes.push_back(doc("file-mode", "On `<input type=file>`: `open` (the default), `save` (a path to write to, which need not exist) or `folder` (a folder, as `webkitdirectory` asks).", get_docs_url("classes/class_htmlview.html")));
		attributes.push_back(doc("hold-duration", "Makes the element hold to confirm, as `-godot-hold-duration` does: it takes the time to hold (`0.8s`).", get_docs_url("classes/class_htmlview.html")));
	}
	return attributes;
}

struct CssDocEntry {
	const char *name;
	const char *description;
	const char *anchor; // On the CSS support page; "" for the page itself.
};

static const CssDocEntry property_docs[] = {
	{ "-godot-text-rendering", "Which glyphs draw the element's text: `auto` (the view's setting), `bitmap` (hinted atlas glyphs, crisp at small sizes) or `msdf` (distance field glyphs, sharp at any scale). Layout does not change.", "#text-rendering" },
	{ "-godot-stylebox", "Draws a Godot `StyleBox` resource (`url(res://...)`) between the element's background and its border.", "#godot-properties" },
	{ "-godot-material", "Draws the element and what is inside it through a Godot `ShaderMaterial` resource (`url(res://...)`).", "#godot-properties" },
	{ "-godot-shader-params", "Values for the uniforms of the shader of `-godot-material`. A value set from script with `set_shader_parameter()` wins.", "#godot-properties" },
	{ "-godot-material-margin", "How far past the element's border box a `-godot-material` layer draws, so an effect that spills out is not cut off.", "#godot-properties" },
	{ "-godot-edge-color", "A 1px ring drawn on the border box edge, over the background and under the content. The built-in form control look uses it.", "#godot-properties" },
	{ "-godot-focus-wrap", "`wrap` makes gamepad and keyboard focus wrap round at the edges of this container.", "#godot-properties" },
	{ "-godot-layer", "Which rectangle an element in the top layer (a popover, a dialog, a picker, a menu, a tooltip) is laid out in: `view` is the view, so it is cut off at the view's edge; `viewport` is the whole viewport, so it may leave the view, flipping and clamping at the screen. `auto` (the default) is `viewport` for the built-in pickers, menus and tooltips and for popovers placed against an anchor, `view` for the rest.", "#godot-properties" },
	{ "-godot-scroll-follow", "`end` keeps a scroll container at its end as content is added (a log, a chat), until the user scrolls away from the end; scrolling back to the end follows it again.", "#godot-properties" },
	{ "-godot-focus-group", "Keeps the arrow keys and D-pad inside this container, leaving only by the directions listed (`group [left] [right] [up] [down]`), and remembers its last focused child.", "#godot-properties" },
	{ "-godot-hold-duration", "Makes the element hold to confirm: the time the player has to hold it. Raises `holdstart`, `holdprogress`, `holdcomplete` and `holdcancel`, and sets `--hold-progress` from 0 to 1.", "#godot-properties" },
	{ "-godot-haptic", "A haptic preset (`tick`, `light`, `medium`, `heavy` or `rumble`) played on the gamepad when the element is activated.", "#godot-properties" },
	{ "-godot-sound-hover", "The UI sound played when the pointer moves onto the element: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-press", "The UI sound played when the element is pressed: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-focus", "The UI sound played when the element gets focus: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-open", "The UI sound played for the `open` cue: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-close", "The UI sound played for the `close` cue: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-change", "The UI sound played when the element's value changes: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-drag", "The UI sound played for the `drag` cue: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-drop", "The UI sound played for the `drop` cue: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-error", "The UI sound played for the `error` cue: a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-sound-type", "The UI sound played for the `type` cue (the typewriter): a name from the sound theme, or `url(res://...)`.", "#godot-properties" },
	{ "-godot-text-effect", "Animates each glyph of the element's text with a preset (`wave`, `shake`, `jitter`, `tornado`, `pulse`, `rainbow`, `fade-in`, `pop`) or with an expression of your own. Several can be listed.", "#godot-properties" },
	{ "-godot-effect", "A built-in shader effect on the element and what is inside it, drawn through the same layer as `-godot-material`: `glow(4px #fc0)`, `dissolve(0.4)`, `shine(0.5)`, `colorize(0.5)` (0 is greyscale), `crt(1)`. A shorthand for `-godot-material`, `-godot-shader-params` and `-godot-material-margin`, so the values animate and transition.", "#godot-properties" },
	{ "-godot-outline", "A ring round the glyphs of the text and the raster pictures (`<img>`, canvas, video) of the element and what is inside it: `-godot-outline: 1px #000`. Drawn in one pass, with no filter group. The width and the colour animate.", "#godot-properties" },
	{ "-godot-typewriter", "Reveals the element's text over time, one grapheme, word or line at a time: the pace is a time per unit or characters per second (`40cps`). The text of `::before` and `::after` is typed in its place, and an element inside with a `-godot-typewriter` of its own is typed by it when this one gets to it.", "#godot-properties" },
	{ "-godot-typewriter-pauses", "Extra waits of the typewriter after certain characters: pairs of a string of characters and a time, such as `\".,\" 0.2s`.", "#godot-properties" },
	{ "-godot-typewriter-speed", "A factor on the speed of the typewriter inside the element: 2 is twice as fast, 0.5 half. It inherits.", "#godot-properties" },
	{ "-godot-sound-volume", "A multiplier for the volume of the element's UI sounds.", "#godot-properties" },
	{ "-godot-sound-pitch", "A multiplier for the pitch of the element's UI sounds.", "#godot-properties" },
};

static const CssDocEntry pseudo_class_docs[] = {
	{ "-godot-gamepad", "Matches the focused element when focus was moved by gamepad navigation. Give it something obvious, since a controller has no pointer.", "#godot-selectors" },
	{ "-godot-dragging", "Matches the element being dragged.", "#godot-properties" },
	{ "-godot-drop-target", "Matches the element that accepted a drop by cancelling `dragover`.", "#godot-properties" },
	{ "-godot-drag-image", "Matches the dragged element while its drag image is captured, so a style sheet can restyle the image.", "#godot-properties" },
	{ "-godot-inert", "Matches an element the `inert` attribute, a modal dialog or a covered screen took out of focus, hit testing and events.", "#godot-properties" },
	{ "-godot-modal", "Matches a `<dialog>` that was opened as a modal (the same as `:modal`).", "#godot-properties" },
	{ "-godot-holding", "Matches an element while the player is holding it to confirm (`-godot-hold-duration`).", "#godot-properties" },
	{ "-godot-device", "Matches while the player's last device is the argument: `keyboard`, `mouse`, `gamepad`, `touch`, or the pad in use (`xbox`, `playstation`, `switch`, `generic`). Matches the document element, so write it as an ancestor: `:-godot-device(gamepad) .hint`.", "#godot-properties" },
	{ "-godot-native", "In the user agent style sheet: the browser's native look of a control, dropped by `appearance: none`.", "#godot-properties" },
	{ "-godot-native-auto", "In the user agent style sheet: the native look of the classic (`appearance: auto`) control only.", "#godot-properties" },
	{ "-godot-native-base", "In the user agent style sheet: the native look of the customisable (`appearance: base-select`) control only.", "#godot-properties" },
	{ "-godot-vertical-lr", "In the user agent style sheet: the same as -godot-vertical, for vertical-lr only.", "#godot-properties" },
	{ "-godot-vertical", "In the user agent style sheet: a pseudo-element or part whose control runs down the page (a vertical writing mode).", "#godot-properties" },
	{ "-godot-themed", "In the user agent style sheet: the part of the native look an author border or background takes away.", "#godot-properties" },
	{ "-godot-top-layer", "Matches an element that is in the top layer of the view (a modal dialog, a popover, a full-screen video).", "#godot-properties" },
	{ "-godot-selected", "In the built-in date picker: the selected day.", "#godot-properties" },
	{ "-godot-today", "In the built-in date picker: today's date.", "#godot-properties" },
	{ "-godot-outside", "In the built-in date picker: a day that is outside the month shown.", "#godot-properties" },
};

struct PartGroup {
	const char *prefix; // After `-godot-`.
	const char *words;
};

static const PartGroup part_groups[] = {
	{ "calendar", "the date picker's calendar" },
	{ "color", "the colour picker" },
	{ "select", "the drop-down of a `<select>`" },
	{ "media", "the controls of a `<video>` or `<audio>`" },
	{ "time", "the time picker" },
	{ "file", "an `<input type=file>`" },
	{ "slider", "an `<input type=range>`" },
	{ "tooltip", "the tooltip" },
	{ "validation", "the form validation message" },
	{ "picker", "a picker popup" },
};

LangNameDoc LangCatalog::get_css_doc(LangCssKind p_kind, const String &p_name) {
	LangNameDoc result;
	result.name = p_name;
	const CssDocEntry *table = nullptr;
	int count = 0;
	if (p_kind == LANG_CSS_PROPERTY) {
		table = property_docs;
		count = sizeof(property_docs) / sizeof(property_docs[0]);
	} else if (p_kind == LANG_CSS_PSEUDO_CLASS) {
		table = pseudo_class_docs;
		count = sizeof(pseudo_class_docs) / sizeof(pseudo_class_docs[0]);
	}
	for (int i = 0; i < count; i++) {
		if (p_name == table[i].name) {
			result.description = table[i].description;
			result.doc_url = get_docs_url(String("tutorials/ui/html_ui/supported_css.html") + table[i].anchor);
			return result;
		}
	}
	if (p_kind == LANG_CSS_PSEUDO_ELEMENT && p_name.begins_with("-godot-")) {
		const String rest = p_name.substr(7);
		result.description = "A part of one of the engine's built-in controls, which a style sheet can restyle.";
		for (const PartGroup &g : part_groups) {
			if (rest == g.prefix || rest.begins_with(String(g.prefix) + "-")) {
				result.description = vformat("A part of %s, which a style sheet can restyle.", g.words);
				break;
			}
		}
		result.doc_url = get_docs_url("tutorials/ui/html_ui/supported_css.html#godot-properties");
	}
	return result;
}

const Vector<LangNameDoc> &LangCatalog::get_custom_property_families() {
	static Vector<LangNameDoc> families;
	if (families.is_empty()) {
		families.push_back(doc("--theme-", "An item of the `Theme` that styles the view, read as `var(--theme-<Type>-<item>)`, for example `var(--theme-Button-font_color)`. A colour is a colour, a constant or a font size is in px.", get_docs_url("tutorials/ui/theme_stylesheets.html")));
	}
	return families;
}

} // namespace HtmlUI
