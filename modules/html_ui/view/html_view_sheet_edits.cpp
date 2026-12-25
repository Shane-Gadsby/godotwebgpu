/**************************************************************************/
/*  html_view_sheet_edits.cpp                                             */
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

#include "css_style_sheet.h"
#include "html_view.h"

#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// An edit of a style sheet, or a value of the theme that moved, without the whole page restyled (task 688). Before, either one asked for
// the whole job: every <style> of the document parsed again, every sheet handed to the style engine, every element restyled, the fonts
// registered again and the page laid out in full. Now:
//  - a <style> element whose text did not change keeps its sheet (and its parse); only the one whose text changed parses again;
//  - the sheets that were parsed again (CssStyleSheet keeps the rules it replaced, CssStyleSheetData::previous) are compared rule by rule
//    with what they were: the rules at the front and at the back that are the same text are the same, and the ones between are the rules
//    that changed. The elements those rules (the old ones and the new ones) match are the elements to restyle, and no others;
//  - the theme's variables are two small sheets of `:root` rules, so a value that moved is one of these edits that reaches the root, and the
//    style engine's own walk takes the custom property to the elements that read it (they are the ones that restyle in full).
// Anything this cannot tell is the old job: the sheets of the page are not the same list, an edited sheet has an at-rule (or a rule
// that nests another) among the changed rules, a pseudo-element it does not know the subject of, or more than a few hundred rules differ.

using namespace HtmlUI;

bool HtmlView::sheet_edits_incremental = true;

namespace {

static constexpr int MAX_CHANGED_SELECTORS = 256;
static constexpr uint64_t MAX_MATCH_WORK = 20000000; // elements x selectors

bool same_text(const CssStyleSheetData &p_a, const SourceSpan &p_span_a, const CssStyleSheetData &p_b, const SourceSpan &p_span_b) {
	if (!p_span_a.is_valid() || !p_span_b.is_valid()) {
		return false;
	}
	const int length = p_span_a.end - p_span_a.begin;
	if (length < 0 || length != p_span_b.end - p_span_b.begin || p_span_a.end > p_a.source.length() || p_span_b.end > p_b.source.length()) {
		return false;
	}
	const char32_t *a = p_a.source.ptr() + p_span_a.begin;
	const char32_t *b = p_b.source.ptr() + p_span_b.begin;
	for (int i = 0; i < length; i++) {
		if (a[i] != b[i]) {
			return false;
		}
	}
	return true;
}

bool same_rule(const CssStyleSheetData &p_a, int p_index_a, const CssStyleSheetData &p_b, int p_index_b) {
	const CssRule &a = p_a.rules[p_index_a];
	const CssRule &b = p_b.rules[p_index_b];
	return a.type == b.type && same_text(p_a, a.span, p_b, b.span);
}

// A rule among the changed ones: a plain style rule is its selectors; anything else (an at-rule, a rule with rules nested in it, a
// pseudo-element whose subject is not the element it hangs on) is not something this can follow.
bool add_changed_rule(const CssStyleSheetData &p_sheet, int p_index, LocalVector<const Selector *> &r_selectors) {
	const CssRule &rule = p_sheet.rules[p_index];
	if (rule.type != CSS_RULE_STYLE || !rule.nested_rules.is_empty()) {
		return false;
	}
	for (const Selector &selector : rule.selectors.selectors) {
		switch (selector.pseudo_element) {
			case PSEUDO_ELEMENT_NONE:
			case PSEUDO_ELEMENT_BEFORE:
			case PSEUDO_ELEMENT_AFTER:
			case PSEUDO_ELEMENT_PLACEHOLDER:
			case PSEUDO_ELEMENT_SELECTION:
			case PSEUDO_ELEMENT_MARKER:
			case PSEUDO_ELEMENT_FIRST_LINE:
			case PSEUDO_ELEMENT_FIRST_LETTER:
			case PSEUDO_ELEMENT_DETAILS_CONTENT:
				break;
			default:
				return false;
		}
		r_selectors.push_back(&selector);
	}
	return true;
}

// The selectors of the rules that differ between what a sheet was and what it is now. False: something that differs is not a plain rule.
bool collect_changed_selectors(const CssStyleSheetData &p_old, const CssStyleSheetData &p_new, LocalVector<const Selector *> &r_selectors) {
	const int n = p_old.top_level.size();
	const int m = p_new.top_level.size();
	int front = 0;
	while (front < n && front < m && same_rule(p_old, p_old.top_level[front], p_new, p_new.top_level[front])) {
		front++;
	}
	int back = 0;
	while (back < n - front && back < m - front && same_rule(p_old, p_old.top_level[n - 1 - back], p_new, p_new.top_level[m - 1 - back])) {
		back++;
	}
	for (int i = front; i < n - back; i++) {
		if (!add_changed_rule(p_old, p_old.top_level[i], r_selectors)) {
			return false;
		}
	}
	for (int i = front; i < m - back; i++) {
		if (!add_changed_rule(p_new, p_new.top_level[i], r_selectors)) {
			return false;
		}
	}
	return true;
}

bool same_entry_list(const Vector<StyleSheetEntry> &p_a, const Vector<StyleSheetEntry> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		const StyleSheetEntry &a = p_a[i];
		const StyleSheetEntry &b = p_b[i];
		if (a.sheet != b.sheet || a.origin != b.origin || a.order != b.order || a.in_layer != b.in_layer || a.layer != b.layer || a.declare_layers != b.declare_layers || a.confine_tag != b.confine_tag || a.confine_tags != b.confine_tags || a.import_rules.size() != b.import_rules.size()) {
			return false;
		}
		for (int j = 0; j < a.import_rules.size(); j++) {
			if (a.import_rules[j] != b.import_rules[j]) {
				return false;
			}
		}
	}
	return true;
}

} // namespace

// The <style> elements and <link rel=stylesheet> elements of the document are the sheets the view has, in the same order: the text of a
// <style> that moved is put into its sheet (which parses it again), and the others are left alone. False: they are not the same list.
bool HtmlView::_refresh_document_sheets_in_place() {
	static const StringName link_tag("link"), style_tag("style"), rel_attr("rel"), href_attr("href");
	if (dom.size() == 0 || !dom.is_alive(dom.get_document())) {
		return false;
	}
	const String doc_path = _document_path();
	int index = 0;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		const HtmlUI::Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT || node.inert) {
			continue;
		}
		if (node.tag == link_tag) {
			const String *rel = dom.get_attribute(n, rel_attr);
			const String *href = dom.get_attribute(n, href_attr);
			if (!rel || !href || !(" " + rel->to_lower() + " ").contains(" stylesheet ") || href->begins_with("http:") || href->begins_with("https:") || href->begins_with("data:") || href->begins_with("//")) {
				continue;
			}
			String path = *href;
			if (!path.contains("://") && !path.begins_with("/") && !doc_path.is_empty()) {
				path = doc_path.get_base_dir().path_join(path).simplify_path();
			}
			if (!gate.allows_path(path)) {
				continue;
			}
			if (index >= sheet_origins.size() || sheet_origins[index].style_node != INVALID_NODE || sheet_origins[index].file != path) {
				return false; // another file, or one that was not a sheet before
			}
			index++;
		} else if (node.tag == style_tag) {
			if (index >= sheet_origins.size() || sheet_origins[index].style_node != n || index >= document_sheets.size()) {
				return false; // a <style> that was not there, or not there in this place
			}
			const String text = dom.get_text_content(n);
			if (document_sheets[index]->get_source() != text) {
				document_sheets.write[index]->set_source(text);
			}
			SheetOrigin &origin = sheet_origins.write[index];
			origin.text_offset = -1;
			if (node.first_child != INVALID_NODE && dom.get(node.first_child).type == NODE_TEXT && dom.get_span(node.first_child).is_valid() && node.first_child == node.last_child) {
				origin.text_offset = dom.get_span(node.first_child).begin;
			}
			index++;
		}
	}
	return index == sheet_origins.size() && index == document_sheets.size();
}

bool HtmlView::_update_sheets_incrementally() {
	if (!sheet_edits_incremental || sheet_entries.is_empty() || dom.size() == 0 || !dom.is_alive(dom.get_document())) {
		return false;
	}
	Vector<StyleSheetEntry> old_entries = sheet_entries;
	if (!_refresh_document_sheets_in_place()) {
		return false;
	}
	_rebuild_sheet_entries();
	// A sheet that shared its parse has one of its own after its first edit: it is the same sheet, at another address.
	for (int i = 0; i < old_entries.size() && i < sheet_entries.size(); i++) {
		const CssStyleSheetData *now = sheet_entries[i].sheet;
		if (now && now != old_entries[i].sheet && now->previous.is_valid() && static_cast<const CssPreviousSheet *>(now->previous.ptr())->data->revision == old_entries[i].revision) {
			old_entries.write[i].sheet = now;
		}
	}
	// The two sheets of values (the theme's and the ones set at runtime) come the first time a value is read, and are rules of the root
	// only: they are the one difference in the list that is not the whole job.
	const CssStyleSheetData *values_sheets[2] = { theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr, style_overrides_sheet.is_valid() ? &style_overrides_sheet->get_data() : nullptr };
	const auto without_values = [&](const Vector<StyleSheetEntry> &p_list) {
		Vector<StyleSheetEntry> kept;
		for (const StyleSheetEntry &e : p_list) {
			if (!e.sheet || (e.sheet != values_sheets[0] && e.sheet != values_sheets[1])) {
				kept.push_back(e);
			}
		}
		return kept;
	};
	if (!same_entry_list(without_values(old_entries), without_values(sheet_entries))) {
		return false; // a sheet came, went or moved: the whole job
	}
	LocalVector<const Selector *> changed;
	HashSet<const CssStyleSheetData *> seen;
	const CssStyleSheetData no_rules;
	for (int i = 0; i < sheet_entries.size(); i++) {
		const CssStyleSheetData *sheet = sheet_entries[i].sheet;
		if (!sheet || seen.has(sheet)) {
			continue;
		}
		seen.insert(sheet);
		int was = -1;
		for (int j = 0; j < old_entries.size() && was < 0; j++) {
			if (old_entries[j].sheet == sheet) {
				was = j;
			}
		}
		if (was < 0) {
			// Not there before: one of the sheets of values (the list is otherwise the same). Every rule of it is new.
			if ((sheet != values_sheets[0] && sheet != values_sheets[1]) || !collect_changed_selectors(no_rules, *sheet, changed)) {
				return false;
			}
			continue;
		}
		if (sheet->revision == old_entries[was].revision) {
			continue; // the parse the engine has
		}
		if (old_entries[was].revision == 0 || sheet->previous.is_null()) {
			return false;
		}
		const CssPreviousSheet *previous = static_cast<const CssPreviousSheet *>(sheet->previous.ptr());
		if (previous->data->revision != old_entries[was].revision) {
			return false; // edited more than once since the engine took it: the rules in between are gone
		}
		if (!collect_changed_selectors(*previous->data, *sheet, changed) || changed.size() > MAX_CHANGED_SELECTORS) {
			return false;
		}
	}
	if (uint64_t(changed.size()) * uint64_t(dom.size()) > MAX_MATCH_WORK) {
		return false;
	}
	// The elements the changed rules match, old rules and new, are restyled; each one's descendants follow through what they inherit.
	uint32_t marked = 0;
	if (!changed.is_empty()) {
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			for (const Selector *selector : changed) {
				if (css_selector_matches(*selector, dom, n)) {
					dom.mark_dirty(n, DIRTY_STYLE);
					marked++;
					break;
				}
			}
		}
	}
	sheet_edit_marked = marked;
	_tooling_warn_css();
	for (StyleSheetEntry &e : sheet_entries) {
		e.revision = e.sheet ? e.sheet->revision : 0;
	}
	// The index is made again from the new rules, but no element restyles for it: the ones marked above are the ones that do.
	style_engine.set_sheets_adding_unmatched(sheet_entries);
	return true;
}
