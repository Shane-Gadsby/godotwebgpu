/**************************************************************************/
/*  lang_catalog.h                                                        */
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

#pragma once

#include "lang_types.h"

namespace HtmlUI {

struct LangBindingKind {
	String name; // "text", "class", "attr.<name>" (what follows `bind:`)
	String syntax; // "bind:attr.<name>"
	String description;
	bool takes_suffix = false; // The name needs a part after a dot: bind:attr.<name>, bind:style.<property>[.<unit>]
	bool suffix_is_optional = false; // bind:class and bind:class.<name>
};

// A name of the dialect with the words that explain it, for completion lists, hover cards and the files generated for other editors
// (web-types.json, VS Code custom data).
struct LangNameDoc {
	String name;
	String description;
	String doc_url; // "" when the documentation has no page for it.
	bool flag = false; // An attribute that is written without a value (`loop`).
};

// An element only this dialect has (`godot-slot`), with the attributes it reads. Components are not here: the project index has them.
struct LangElementInfo {
	String name;
	String description;
	String doc_url;
	Vector<LangNameDoc> attributes;
};

enum LangCssKind {
	LANG_CSS_PROPERTY,
	LANG_CSS_PSEUDO_CLASS,
	LANG_CSS_PSEUDO_ELEMENT,
};

// The fixed vocabulary of the dialect that is not in a table elsewhere: what bind: and on: accept, the elements and the words that
// explain the dialect's CSS. (The CSS side is tabled where the engine reads it: css_get_supported_properties(),
// css_property_info(), css_get_pseudo_class_names(); the list of what is ignored is css_lint. Those say what exists, this says what
// it is for.) Completion, hover and the web-types generator read these.
class LangCatalog {
public:
	// bind:text, bind:html, bind:attr.<name>, bind:class[.<name>], bind:style.<property>[.<unit>], bind:if, bind:show, bind:for,
	// bind:key, bind:value, bind:checked.
	static const Vector<LangBindingKind> &get_binding_kinds();
	// p_name is what follows `bind:`.
	static bool is_known_binding(const String &p_name);
	// The event types the page's documentation lists for on:<event> (any type works; these are the common ones).
	static const Vector<String> &get_event_names();
	// What on:<event> does for one event type; a sentence for any name.
	static String get_event_description(const String &p_event);
	// Units commonly written in a bind:style.<property>.<unit> suffix: any CSS unit is appended as written, and `pct` means `%`.
	static const Vector<String> &get_style_binding_units();

	// The documentation's wiki, and the full address of one of its pages (`HTML-CSS-UI-CSS-Support#godot-extensions`).
	static String get_docs_url(const String &p_page);
	// The page that says what the bind: attributes, on: handlers and components are.
	static String get_binding_docs_url();
	static String get_event_docs_url();
	static String get_component_docs_url();

	// The elements this dialect adds to HTML (godot-slot, godot-input, lottie), with their attributes.
	static const Vector<LangElementInfo> &get_elements();
	// Attributes this dialect reads on any element (hold-duration).
	static const Vector<LangNameDoc> &get_global_attributes();

	// The words for a -godot-* property, pseudo-class or pseudo-element; the name is the CSS name (`-godot-stylebox`, `-godot-gamepad`,
	// `-godot-calendar-day`), the description is empty for one the table has no words for.
	static LangNameDoc get_css_doc(LangCssKind p_kind, const String &p_name);
	// The dialect's own custom property families: `--theme-` (a Theme item as var(--theme-Button-font_color)).
	static const Vector<LangNameDoc> &get_custom_property_families();
};

} // namespace HtmlUI
