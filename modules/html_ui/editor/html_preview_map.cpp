/**************************************************************************/
/*  html_preview_map.cpp                                                  */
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

#include "html_preview_map.h"

namespace HtmlUI {

// ---- Selectors ----

String PreviewMap::simplify_selector(const String &p_selector) {
	String out;
	bool in_space = false;
	for (int i = 0; i < p_selector.length(); i++) {
		char32_t c = p_selector[i];
		if (c == '/' && i + 1 < p_selector.length() && p_selector[i + 1] == '*') {
			int end = p_selector.find("*/", i + 2);
			if (end < 0) {
				break;
			}
			i = end + 1;
			in_space = true;
			continue;
		}
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
			in_space = true;
			continue;
		}
		if (in_space && !out.is_empty()) {
			out += " ";
		}
		in_space = false;
		out += String::chr(c);
	}
	return out;
}

// The parts of a selector list at its top level.
static Vector<String> _split_list(const String &p_selector) {
	Vector<String> parts;
	int depth = 0;
	int start = 0;
	char32_t quote = 0;
	for (int i = 0; i < p_selector.length(); i++) {
		const char32_t c = p_selector[i];
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth--;
		} else if (c == ',' && depth == 0) {
			parts.push_back(p_selector.substr(start, i - start).strip_edges());
			start = i + 1;
		}
	}
	parts.push_back(p_selector.substr(start).strip_edges());
	return parts;
}

static bool _is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '-' || p_c == '_' || p_c > 127;
}

// Pseudo-classes of a pointer, focus or navigation state: a page at rest has no element in them, so a rule written for one is
// shown on the elements it would apply to.
static bool _is_state_pseudo(const String &p_name) {
	static const char *names[] = { "hover", "active", "focus", "focus-visible", "focus-within", "visited", "target", "target-within", "-godot-pressed", "-godot-hover", "-godot-focus", nullptr };
	const String lower = p_name.to_lower();
	for (int i = 0; names[i]; i++) {
		if (lower == names[i]) {
			return true;
		}
	}
	return false;
}

String PreviewMap::matching_query(const String &p_selector) {
	Vector<String> parts = _split_list(p_selector);
	String result;
	for (int p = 0; p < parts.size(); p++) {
		const String &part = parts[p];
		String out;
		int depth = 0;
		for (int i = 0; i < part.length(); i++) {
			const char32_t c = part[i];
			if (c == '(' || c == '[') {
				depth++;
			} else if (c == ')' || c == ']') {
				depth--;
			}
			if (c == ':' && depth == 0) {
				int j = i;
				while (j < part.length() && part[j] == ':') {
					j++;
				}
				const int colons = j - i;
				int k = j;
				while (k < part.length() && _is_ident_char(part[k])) {
					k++;
				}
				const String name = part.substr(j, k - j);
				if (colons >= 2 || _is_state_pseudo(name)) {
					if (k < part.length() && part[k] == '(') { // The arguments go with it.
						int d = 0;
						int m = k;
						for (; m < part.length(); m++) {
							if (part[m] == '(') {
								d++;
							} else if (part[m] == ')' && --d == 0) {
								break;
							}
						}
						k = MIN(m + 1, part.length());
					}
					const String last = out.is_empty() ? String() : out.substr(out.length() - 1);
					if (out.is_empty() || last == " " || last == ">" || last == "+" || last == "~" || last == "(") {
						out += "*";
					}
					i = k - 1;
					continue;
				}
			}
			out += String::chr(c);
		}
		if (out.strip_edges().is_empty()) {
			out = "*";
		}
		const String tail = out.substr(out.length() - 1);
		if (tail == ">" || tail == "+" || tail == "~") {
			out += "*";
		}
		result += (p > 0 ? ", " : "") + out;
	}
	return result;
}

// ---- Rules ----

static String _compose_selector(const String &p_own, const String &p_parent) {
	if (p_parent.is_empty()) {
		return p_own;
	}
	Vector<String> parts = _split_list(p_own);
	String out;
	for (int i = 0; i < parts.size(); i++) {
		String part = parts[i];
		if (part.contains("&")) {
			part = part.replace("&", ":is(" + p_parent + ")");
		} else {
			part = ":is(" + p_parent + ") " + part;
		}
		out += (i > 0 ? ", " : "") + part;
	}
	return out;
}

Vector<PreviewRule> PreviewMap::get_rules(const LangDocument &p_document) {
	Vector<PreviewRule> out;
	const Vector<LangSheet> &sheets = p_document.get_sheets();
	for (int si = 0; si < sheets.size(); si++) {
		const LangSheet &sheet = sheets[si];
		if (sheet.declarations_only) {
			continue;
		}
		const Vector<CssRule> &rules = sheet.data.rules;
		Vector<int> parent;
		parent.resize(rules.size());
		parent.fill(-1);
		for (int ri = 0; ri < rules.size(); ri++) {
			if (rules[ri].type != CSS_RULE_STYLE) {
				continue;
			}
			for (int n : rules[ri].nested_rules) {
				if (n >= 0 && n < rules.size()) {
					parent.write[n] = ri;
				}
			}
		}
		Vector<String> composed;
		composed.resize(rules.size());
		Vector<String> own_list;
		own_list.resize(rules.size());
		for (int ri = 0; ri < rules.size(); ri++) {
			const CssRule &rule = rules[ri];
			if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid() || !rule.span.is_valid()) {
				continue;
			}
			own_list.write[ri] = simplify_selector(sheet.data.source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin));
		}
		// Parents come before their nested rules in `rules` or after: resolve by walking up.
		for (int ri = 0; ri < rules.size(); ri++) {
			if (own_list[ri].is_empty()) {
				continue;
			}
			Vector<int> chain;
			for (int at = ri; at >= 0 && chain.size() < 16; at = parent[at]) {
				chain.push_back(at);
			}
			String selector;
			for (int i = chain.size() - 1; i >= 0; i--) {
				selector = _compose_selector(own_list[chain[i]], selector);
			}
			composed.write[ri] = selector;
		}
		for (int ri = 0; ri < rules.size(); ri++) {
			if (own_list[ri].is_empty()) {
				continue;
			}
			const CssRule &rule = rules[ri];
			PreviewRule r;
			r.valid = true;
			r.own_selector = own_list[ri];
			r.selector = composed[ri];
			r.query = matching_query(r.selector);
			int begin = rule.prelude_span.begin;
			int end = rule.prelude_span.end;
			while (begin < end && lang_is_space(sheet.data.source[begin])) {
				begin++;
			}
			while (end > begin && lang_is_space(sheet.data.source[end - 1])) {
				end--;
			}
			r.selector_range = LangRange(sheet.base + begin, sheet.base + end);
			r.rule_range = LangRange(sheet.base + rule.span.begin, sheet.base + rule.span.end);
			r.sheet = si;
			r.rule_index = ri;
			out.push_back(r);
		}
	}
	// Source order.
	struct ByPosition {
		bool operator()(const PreviewRule &p_a, const PreviewRule &p_b) const { return p_a.selector_range.begin < p_b.selector_range.begin; }
	};
	out.sort_custom<ByPosition>();
	return out;
}

PreviewRule PreviewMap::find_rule(const LangDocument &p_document, const String &p_selector, int p_line_hint) {
	const String wanted = simplify_selector(p_selector);
	PreviewRule best;
	int best_distance = INT32_MAX;
	for (const PreviewRule &r : get_rules(p_document)) {
		if (r.own_selector != wanted) {
			continue;
		}
		if (p_line_hint < 0) {
			return r;
		}
		const int line = p_document.get_lines().position_at(r.selector_range.begin).line;
		const int distance = Math::abs(line - p_line_hint);
		if (distance < best_distance) {
			best_distance = distance;
			best = r;
		}
	}
	return best;
}

// ---- Offsets ----

int PreviewMap::element_at_offset(const HtmlSourceTree &p_tree, int p_offset) {
	int best = -1;
	int best_length = INT32_MAX;
	for (int i = 1; i < p_tree.nodes.size(); i++) {
		const HtmlSourceNode &n = p_tree.nodes[i];
		if (n.type != HtmlSourceNode::ELEMENT || !n.span.is_valid()) {
			continue;
		}
		const int length = n.span.end - n.span.begin;
		if (p_offset >= n.span.begin && p_offset < n.span.end && length <= best_length) {
			best = i;
			best_length = length;
		}
	}
	// A caret just after an element's last character is in that element, unless the text goes on in an element of its own there.
	int touching = -1;
	int touching_length = -1;
	for (int i = 1; i < p_tree.nodes.size(); i++) {
		const HtmlSourceNode &n = p_tree.nodes[i];
		if (n.type != HtmlSourceNode::ELEMENT || !n.span.is_valid() || n.span.end != p_offset || n.span.begin >= p_offset) {
			continue;
		}
		const int length = n.span.end - n.span.begin;
		const bool inside_best = best < 0 || (p_tree.nodes[best].span.begin <= n.span.begin && p_tree.nodes[best].span.end >= n.span.end);
		if (inside_best && length > touching_length && length < best_length) {
			touching = i;
			touching_length = length;
		}
	}
	if (touching >= 0 && !(best >= 0 && p_tree.nodes[best].span.begin == p_offset)) {
		best = touching;
	}
	// A caret right after a start tag is in that element, not in the child that begins there.
	int opened = -1;
	int opened_length = INT32_MAX;
	for (int i = 1; i < p_tree.nodes.size(); i++) {
		const HtmlSourceNode &n = p_tree.nodes[i];
		if (n.type != HtmlSourceNode::ELEMENT || !n.span.is_valid() || !n.start_tag_span.is_valid() || n.start_tag_span.end != p_offset) {
			continue;
		}
		if (n.span.end - n.span.begin < opened_length) {
			opened = i;
			opened_length = n.span.end - n.span.begin;
		}
	}
	if (opened >= 0 && (best < 0 || (p_tree.nodes[opened].span.begin <= p_tree.nodes[best].span.begin && p_tree.nodes[opened].span.end >= p_tree.nodes[best].span.end))) {
		best = opened;
	}
	return best;
}

PreviewPoint PreviewMap::at_offset(const LangDocument &p_document, int p_offset) {
	PreviewPoint point;
	const HtmlSourceTree &tree = p_document.get_tree();
	// The innermost region that is not the file itself.
	const Vector<LangRegion> &regions = p_document.get_regions();
	int region = -1;
	int best_length = INT32_MAX;
	for (int i = 0; i < regions.size(); i++) {
		const LangRegion &r = regions[i];
		const bool root = i == 0 && (r.kind == REGION_HTML || (r.kind == REGION_CSS_SHEET && p_document.get_file_kind() == FILE_CSS));
		if (root || !r.range.touches(p_offset)) {
			continue;
		}
		if (r.range.length() <= best_length) {
			region = i;
			best_length = r.range.length();
		}
	}
	if (region < 0 && p_document.get_file_kind() == FILE_CSS && !regions.is_empty()) {
		region = 0;
	}
	if (region >= 0 && regions[region].kind == REGION_CSS_SHEET) {
		// The innermost style rule holding the offset.
		const LangRegion &r = regions[region];
		PreviewRule best;
		int best_span = INT32_MAX;
		for (const PreviewRule &rule : get_rules(p_document)) {
			if (rule.sheet != r.sheet || !rule.rule_range.touches(p_offset)) {
				continue;
			}
			if (rule.rule_range.length() <= best_span) {
				best = rule;
				best_span = rule.rule_range.length();
			}
		}
		if (best.valid) {
			point.kind = PreviewPoint::RULE;
			point.rule = best;
		}
		if (r.node >= 0 && tree.is_valid_node(r.node)) {
			point.node = r.node;
		}
		return point;
	}
	if (region >= 0 && regions[region].node >= 0 && tree.is_valid_node(regions[region].node)) {
		int node = regions[region].node;
		if (tree.get(node).type != HtmlSourceNode::ELEMENT) {
			node = tree.get(node).parent;
		}
		if (tree.is_valid_node(node) && tree.get(node).type == HtmlSourceNode::ELEMENT) {
			point.kind = PreviewPoint::ELEMENT;
			point.node = node;
			return point;
		}
	}
	const int node = element_at_offset(tree, p_offset);
	if (node >= 0) {
		point.kind = PreviewPoint::ELEMENT;
		point.node = node;
	}
	return point;
}

// ---- The page's own report ----

PreviewRuleHit PreviewMap::pick_rule(const Array &p_entries) {
	PreviewRuleHit hit;
	bool best_overridden = true;
	int64_t best_specificity = -1;
	for (int i = 0; i < p_entries.size(); i++) {
		if (p_entries[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary e = p_entries[i];
		const String kind = e.get("kind", String());
		if (kind != "style" && kind != "link") {
			continue;
		}
		const bool overridden = bool(e.get("overridden", false)) || bool(e.get("invalid", false)); // a dropped declaration styles nothing
		const int64_t specificity = e.get("specificity", 0);
		const bool better = !hit.found || (best_overridden && !overridden) || (best_overridden == overridden && specificity > best_specificity);
		if (!better) {
			continue;
		}
		hit.found = true;
		hit.file = e.get("file", String());
		hit.line = e.get("line", 0);
		hit.selector = e.get("selector", String());
		hit.kind = kind;
		hit.sheet_path = e.get("sheet_path", String());
		best_overridden = overridden;
		best_specificity = specificity;
	}
	return hit;
}

// ---- Pages ----

String PreviewMap::resolve_path(const String &p_page_path, const String &p_href) {
	if (p_href.contains("://")) {
		return p_href.simplify_path();
	}
	if (p_href.begins_with("/")) {
		return p_href;
	}
	return p_page_path.get_base_dir().path_join(p_href).simplify_path();
}

Vector<String> PreviewMap::pages_using_stylesheet(const Vector<Ref<LangDocument>> &p_documents, const String &p_css_path) {
	Vector<String> out;
	for (const Ref<LangDocument> &doc : p_documents) {
		if (doc.is_null() || doc->get_file_kind() != FILE_HTML) {
			continue;
		}
		const HtmlSourceTree &tree = doc->get_tree();
		for (int i = 1; i < tree.nodes.size(); i++) {
			const HtmlSourceNode &n = tree.nodes[i];
			if (n.type != HtmlSourceNode::ELEMENT || n.tag != "link") {
				continue;
			}
			const HtmlSourceNode::Attr *rel = n.find_attribute("rel");
			const HtmlSourceNode::Attr *href = n.find_attribute("href");
			if (!rel || !href || !rel->value.to_lower().contains("stylesheet") || href->value.is_empty()) {
				continue;
			}
			if (resolve_path(doc->get_path(), href->value) == p_css_path) {
				out.push_back(doc->get_path());
				break;
			}
		}
	}
	out.sort();
	return out;
}

Vector<String> PreviewMap::pages_using_component(const Vector<Ref<LangDocument>> &p_documents, const String &p_tag) {
	Vector<String> out;
	for (const Ref<LangDocument> &doc : p_documents) {
		if (doc.is_null() || doc->get_file_kind() != FILE_HTML) {
			continue;
		}
		const HtmlSourceTree &tree = doc->get_tree();
		for (int i = 1; i < tree.nodes.size(); i++) {
			if (tree.nodes[i].type == HtmlSourceNode::ELEMENT && tree.nodes[i].tag == p_tag) {
				out.push_back(doc->get_path());
				break;
			}
		}
	}
	out.sort();
	return out;
}

// ---- Layout ----

PreviewLayout PreviewLayout::compute(float p_width, bool p_prefer_beside, bool p_source, bool p_panels, bool p_prefer_dom, float p_min_source, float p_panels_width) {
	struct Step {
		bool beside = false;
		bool dom = false;
		float panels = 0;
		bool panels_beside = false;
	};
	const bool want_beside = p_prefer_beside && p_source;
	// The width the user gave the Styles pane (never below the narrow one). The narrow step takes the default width back to its least to
	// keep the source beside the preview; a width the user chose is kept, and the source goes under the preview instead.
	const float panels_wide = MAX(p_panels_width, MIN_PANELS_NARROW);
	const bool narrowing = panels_wide <= MIN_PANELS;
	const Step steps[] = {
		{ true, true, panels_wide, true },
		{ true, false, panels_wide, true },
		{ true, false, MIN_PANELS_NARROW, true },
		{ false, true, panels_wide, true },
		{ false, false, panels_wide, true },
		{ false, false, panels_wide, false },
	};
	PreviewLayout layout;
	layout.show_dom = p_prefer_dom;
	layout.panels_beside = p_panels;
	layout.source_beside = p_prefer_beside;
	for (const Step &step : steps) {
		if (step.beside && !want_beside) {
			continue; // Not wanted (or no source): start where it is not beside.
		}
		if (step.panels < panels_wide && !narrowing) {
			continue; // The narrow step: not for a width the user chose.
		}
		const bool dom = step.dom && p_prefer_dom;
		const bool panels = step.panels_beside && p_panels;
		const float beside_width = (panels ? step.panels : 0) + (dom ? MIN_DOM : 0); // What the Styles pane and the element list take.
		const float need = (step.beside ? MIN_PREVIEW_BESIDE + p_min_source : MAX(MIN_PREVIEW, p_source ? p_min_source : 0.0f)) + beside_width;
		layout.source_beside = step.beside ? true : (p_source ? false : p_prefer_beside);
		layout.show_dom = dom;
		layout.panels_beside = panels;
		layout.panels_width = step.panels;
		layout.preview_width = MAX(p_width - (panels ? step.panels : 0) - (dom ? MIN_DOM : 0) - (step.beside ? p_min_source : 0), 0.0f);
		layout.source_width = step.beside ? p_min_source : MAX(p_width - beside_width, 0.0f);
		if (need <= p_width) {
			break;
		}
	}
	return layout;
}

} // namespace HtmlUI
