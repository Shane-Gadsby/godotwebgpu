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
		for (const char *n : { "click", "dblclick", "contextmenu", "mousedown", "mouseup", "mousemove", "mouseover", "mouseout", "mouseenter", "mouseleave", "pointerdown", "pointerup", "pointermove", "wheel", "keydown", "keyup", "focus", "blur", "focusin", "focusout", "input", "change", "submit", "scroll", "transitionend", "animationend", "dragstart", "dragend", "dragover", "drop" }) {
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

} // namespace HtmlUI
