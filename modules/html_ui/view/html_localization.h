/**************************************************************************/
/*  html_localization.h                                                   */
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

#include "../dom/html_dom.h"

class HtmlView;

namespace HtmlUI {

// Automatic translation of a page, in the manner of Control's auto_translate_mode. The DOM keeps the author's text; layout
// and the form controls ask Dom::get_display_text() / get_display_attribute(), which come here.
//
// - A text node is the message, with its white space collapsed and trimmed (what the page shows, so a paragraph wrapped over
//   source lines is one catalogue entry). Translated through the view's translation domain with the message context of the
//   nearest `data-tr-context`.
// - `translate="no"` (nearest ancestor-or-self with a valid value decides) leaves a subtree alone; `<script>`, `<style>` and
//   `<textarea>` are never translated.
// - `data-tr="KEY"` on an element whose text is one text node makes KEY the message; a missing translation shows the text
//   that is in the page. `data-tr-plural="PLURAL"` with `data-tr-n="N"` goes through tr_n().
// - The text a `bind:text` writes and the attribute a `bind:attr.*` writes are the data's, not the page's, and are not
//   translated unless `translate="yes"` is on the element or an ancestor.
// - The locale decides `lang` and `dir` on the root element (HtmlView.auto_lang / auto_direction).
//
// - A paragraph whose text is mixed with inline elements (`Read the <a href=x>terms</a> and <b>conditions</b>.`) is one message,
//   with the elements as numbered markers: `Read the [1]terms[/1] and [2]conditions[/2].` Elements with no text of their own
//   (`<img>`, `<br>`, `<input>` ...) and those under `translate="no"` are `[3/]`; a literal `[` is `[[` and a literal `]` is `]]`.
//   The message is looked up first; when the catalogue has a translation of it, that translation is cut back into the text nodes
//   of the page (each element's own text goes to its text nodes, the text after an element to the text node after it), so the
//   translator can move words around the elements and leave an element's words out, though not swap two elements. When the
//   catalogue has none, each text node is translated by itself as before. A text node is needed wherever the translation puts
//   text between two elements (a space in the source is enough). `data-tr="KEY"` on the paragraph element names the message.
class ViewLocalization : public TextLocalizer {
	HtmlView *view = nullptr;
	bool applied_dir = false; // `dir` on the root is ours

	// The translation of a paragraph element, as the display text of the text nodes in it, kept while the DOM and the locale stay.
	struct Paragraph {
		uint64_t version = 0;
		uint64_t signature = 0; // what the paragraph is made of when it was translated: see _paragraph_signature()
		uint32_t generation = 0;
		bool translated = false;
		HashMap<NodeId, String> texts;
		HashMap<NodeId, LocalVector<NodeId>> orders; // a container -> its elements in the order the translation has them (only where that is not the DOM's)
	};
	HashMap<NodeId, Paragraph> paragraphs;
	const Paragraph *_paragraph(const Dom &p_dom, NodeId p_root);
	static uint64_t _paragraph_signature(const Dom &p_dom, NodeId p_root);
	NodeId _paragraph_root(const Dom &p_dom, NodeId p_text_node) const;

public:
	bool auto_lang = true;
	bool auto_direction = true;

	void init(HtmlView *p_view);
	void reset() {
		applied_dir = false;
		paragraphs.clear();
	} // The DOM was replaced.

	virtual bool localize_text(const Dom &p_dom, NodeId p_text_node, String &r_out, bool &r_paragraph) override;
	virtual bool localize_attribute(const Dom &p_dom, NodeId p_element, const StringName &p_name, const String &p_source, String &r_out) override;
	virtual bool localize_order(const Dom &p_dom, NodeId p_container, LocalVector<NodeId> &r_elements) override;

	// `lang` and `dir` of the root element from the locale. Called after a load and when the locale changes.
	void apply_root_attributes(Dom &p_dom);
	// The locale changed (or the auto translate mode did): everything shown is asked again.
	void invalidate_all(Dom &p_dom);

	// Godot's `fr_CA` as the `fr-CA` of HTML; the `@variant` and `.encoding` parts of an OS locale are dropped.
	static String locale_to_language_tag(const String &p_locale);
	String get_locale() const;
	bool is_locale_right_to_left() const;
	// What the translations, the locale, the domain and the direction are: two equal signatures give the same text, `lang` and `dir`.
	String get_signature() const;

	// What the author's page said about a text node, for tooling and the tests: the message that was looked up.
	static String message_of(const String &p_text);
	// The message of a paragraph element with its inline elements as markers, or "" when the element is not a paragraph of mixed
	// content (no inline element in it, a block inside it, or no text).
	static String paragraph_message_of(const Dom &p_dom, NodeId p_element);
};

} // namespace HtmlUI
