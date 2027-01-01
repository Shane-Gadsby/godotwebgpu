/**************************************************************************/
/*  style_complete.cpp                                                    */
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

#include "style_complete.h"

#include "../language/lang_document.h"

namespace HtmlUI {

namespace {

const int MAX_ITEMS = 80;

StyleSuggestions complete_in(const String &p_header, const String &p_typed, bool p_name, const Ref<ProjectIndexSnapshot> &p_snapshot) {
	StyleSuggestions out;
	const String text = p_header + p_typed;
	const Ref<LangDocument> doc = LangDocument::analyse("res://styles_pane.css", text);
	if (doc.is_null()) {
		return out;
	}
	const LangCompletionResult result = lang_complete(**doc, text.length(), p_snapshot, LangCompletionEnvironment(), true);
	const int from = CLAMP(int(result.replace.begin) - p_header.length(), 0, p_typed.length());
	out.replace_from = from;
	const String word = p_typed.substr(from).to_lower();
	for (const LangCompletionItem &item : result.items) {
		if (item.is_snippet) {
			continue;
		}
		if (p_name) {
			if (item.kind != COMPLETION_PROPERTY && item.kind != COMPLETION_CUSTOM_PROPERTY) {
				continue;
			}
		} else if (item.kind == COMPLETION_UNIT || item.kind == COMPLETION_EMMET || item.kind == COMPLETION_TEMPLATE) {
			continue;
		}
		if (!word.is_empty() && !item.label.to_lower().begins_with(word)) {
			continue;
		}
		if (item.label.to_lower() == word && item.label == item.insert) {
			continue; // Typed in full: nothing to complete.
		}
		StyleSuggestion s;
		s.label = item.label;
		s.insert = item.insert;
		if (p_name && s.insert.ends_with(": ")) {
			s.insert = s.insert.substr(0, s.insert.length() - 2);
		}
		s.detail = (item.kind == COMPLETION_PROPERTY || item.kind == COMPLETION_VALUE) ? String() : item.detail; // "property" and "value" say nothing in these lists.
		s.has_color = item.has_color;
		s.color = item.color;
		out.items.push_back(s);
		if (out.items.size() >= MAX_ITEMS) {
			break;
		}
	}
	return out;
}

} // namespace

StyleSuggestions StyleComplete::for_name(const String &p_typed, const Ref<ProjectIndexSnapshot> &p_snapshot) {
	return complete_in("a{", p_typed, true, p_snapshot);
}

StyleSuggestions StyleComplete::for_value(const String &p_property, const String &p_typed, const Ref<ProjectIndexSnapshot> &p_snapshot) {
	return complete_in("a{" + p_property + ": ", p_typed, false, p_snapshot);
}

} // namespace HtmlUI
