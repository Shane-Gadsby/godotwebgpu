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

// The fixed vocabulary of the dialect that is not in a table elsewhere: what bind: and on: accept. (The CSS side is already tabled:
// css_get_supported_properties(), css_property_info(), css_property_from_name() in style/css_values.h; the list of what is
// ignored is css_lint.) Completion, hover and the web-types generator read these.
class LangCatalog {
public:
	// bind:text, bind:html, bind:attr.<name>, bind:class[.<name>], bind:style.<property>[.<unit>], bind:if, bind:show, bind:for,
	// bind:key, bind:value, bind:checked.
	static const Vector<LangBindingKind> &get_binding_kinds();
	// p_name is what follows `bind:`.
	static bool is_known_binding(const String &p_name);
	// The event types the page's documentation lists for on:<event> (any type works; these are the common ones).
	static const Vector<String> &get_event_names();
	// Units commonly written in a bind:style.<property>.<unit> suffix: any CSS unit is appended as written, and `pct` means `%`.
	static const Vector<String> &get_style_binding_units();
};

} // namespace HtmlUI
