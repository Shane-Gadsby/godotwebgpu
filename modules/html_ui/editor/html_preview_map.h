/**************************************************************************/
/*  html_preview_map.h                                                    */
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

#include "../language/lang_document.h"

#include "core/variant/array.h"

// What the live preview needs from the language service to go both ways between the code and the page (modules/html_ui/DESIGN.md,
// "Live preview and picking"): the element or the style rule an offset of the text is in, the rule of the text that a rule of the
// running page came from, the selector to ask the page for a rule's elements, and which pages use a style sheet or a component.
// Pure: everything is read from a LangDocument (the code editor's, never analysed again), so the unit tests need no editor.

namespace HtmlUI {

// One style rule of a document, with where its selector is in the text.
struct PreviewRule {
	bool valid = false;
	String own_selector; // As written, white space simplified: what the running page reports for the rule.
	String selector; // Composed with the rules it is nested in (`.card { & .title {} }` is `:is(.card) .title`).
	String query; // `selector` made fit to ask the page: pseudo-elements and the pseudo-classes of a pointer or focus state removed.
	LangRange selector_range; // The selector's text (file offsets).
	LangRange rule_range; // The whole rule, block included.
	int sheet = -1; // Index into LangDocument::get_sheets().
	int rule_index = -1; // Index into that sheet's rules.
};

// What an offset of the text is in: an element of the page, a style rule, or nothing the preview shows.
struct PreviewPoint {
	enum Kind : uint8_t {
		NONE,
		ELEMENT,
		RULE,
	};
	Kind kind = NONE;
	int node = -1; // The HtmlSourceTree node: the element itself, or for a rule in a <style> element the element holding it.
	PreviewRule rule;
};

// The rule a matched declaration of the running page belongs to (HtmlView.get_matched_declarations()), chosen for an element.
struct PreviewRuleHit {
	bool found = false;
	String file; // Where the page says the declaration is ("" for an inline style or a user agent rule).
	int line = 0; // 1-based.
	String selector; // As the page reports it.
	String kind; // "style" (a <style> element), "link" (a linked sheet), "inline" or "ua".
	String sheet_path; // For a linked sheet.
};

class PreviewMap {
public:
	// The element or rule at an offset of the text. A rule wins inside a <style> element or a .css file; a style="" attribute,
	// a binding, a handler and {{ }} give their element.
	static PreviewPoint at_offset(const LangDocument &p_document, int p_offset);
	// The innermost element of the tree whose text holds the offset (a caret just after an element counts), -1 for none.
	static int element_at_offset(const HtmlSourceTree &p_tree, int p_offset);

	// Every style rule of the document, in source order.
	static Vector<PreviewRule> get_rules(const LangDocument &p_document);
	// The rule written with this selector nearest to a 0-based line (-1: the first); invalid when there is none.
	static PreviewRule find_rule(const LangDocument &p_document, const String &p_selector, int p_line_hint = -1);

	// A selector with its white space simplified and its comments removed.
	static String simplify_selector(const String &p_selector);
	// The selector the page can answer for: `a:hover::before` asks for `a`, `:focus` for `*`.
	static String matching_query(const String &p_selector);

	// The declaration of an element's matched list (entries as HtmlView.get_matched_declarations() makes them) whose rule is the one
	// to show: not overridden first, then the most specific, the first of equals. Inline and user agent entries are never chosen.
	static PreviewRuleHit pick_rule(const Array &p_entries);

	// The pages (documents of the project) that link a style sheet, and those that use a component by its tag: sorted paths.
	static Vector<String> pages_using_stylesheet(const Vector<Ref<LangDocument>> &p_documents, const String &p_css_path);
	static Vector<String> pages_using_component(const Vector<Ref<LangDocument>> &p_documents, const String &p_tag);
	// The path a `href` names, against the page that holds it.
	static String resolve_path(const String &p_page_path, const String &p_href);
};

// How the UI screen divides its width (the screen is `p_width` px wide; every size in px at scale 1). The preview and the source
// each keep a usable size: the source is never squeezed below `p_min_source` (a number of text columns, measured by the caller in
// the editor's font), so when the parts do not fit, the first of these that does is taken:
//   1. source beside the preview, element list and Styles pane as they are
//   2. the element list hidden
//   3. the Styles pane narrowed to MIN_PANELS_NARROW
//   4. the source under the preview (both then need only the wider of MIN_PREVIEW and the source), the element list shown
//   5. ... with the element list hidden
//   6. ... with the Styles pane under the preview too
// A narrow window is never made to scroll sideways: the minimum sizes of the parts stay small (each below what its layout needs, so a
// window made smaller always comes back to this) and this decides, from the width the screen is given. When nothing fits, the last one stands (the source then has the whole width under the preview).
struct PreviewLayout {
	bool source_beside = true;
	bool show_dom = true;
	bool panels_beside = true;
	float panels_width = 300; // MIN_PANELS, or MIN_PANELS_NARROW.
	float preview_width = 0; // What the preview gets.
	float source_width = 0; // What the source gets: its minimum beside the preview, the width of the column under it.

	static constexpr float MIN_PREVIEW = 360;
	static constexpr float MIN_PREVIEW_BESIDE = 480; // The source goes beside the preview only when that leaves it this much.
	static constexpr float MIN_SOURCE = 600; // The default of p_min_source: about 70 columns of the editor's font and its gutters.
	static constexpr float MIN_DOM = 200;
	static constexpr float MIN_PANELS = 300;
	static constexpr float MIN_PANELS_NARROW = 240;
	static constexpr float MAX_PANELS = 900; // The most the Styles pane's splitter gives it.

	// p_prefer_beside: the user's choice. p_source: the source is shown at all. p_panels: the Styles pane's tabs are shown.
	// p_panels_width: the width the Styles pane has when it is beside (the user's, from its splitter; MIN_PANELS by default).
	static PreviewLayout compute(float p_width, bool p_prefer_beside, bool p_source, bool p_panels, bool p_prefer_dom = true, float p_min_source = MIN_SOURCE, float p_panels_width = MIN_PANELS);
};

} // namespace HtmlUI
