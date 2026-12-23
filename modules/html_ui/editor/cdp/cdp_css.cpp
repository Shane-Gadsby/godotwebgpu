/**************************************************************************/
/*  cdp_css.cpp                                                           */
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

#include "cdp_css.h"

#include "../../view/html_view.h"
#include "../style_patch.h"
#include "cdp_css_model.h"
#include "cdp_domains.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/config/project_settings.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

namespace HtmlUI {

// The CSS domain: the Styles and Computed panes of Chrome's DevTools over the page the UI main screen has open. Reading is built from what
// the main screen's own Styles pane reads (the page's matched rules, StyleModel's sections) and from the sheets' text, so every rule,
// declaration and selector has the range it has in the file. Writing is text: an edit is checked against the text the sheet has now, turned
// into patches on the file, and written through the screen's own edit path (CdpPage::apply_file_edits), which is one step of the editor's
// undo, shown in the Source view and the Styles pane, and reloads the preview.

static constexpr int MAX_STYLE_TEXT = 256 * 1024; // The text of one style, in characters.
static constexpr int MAX_SHEET_TEXT = 512 * 1024; // The text of a whole sheet.
static constexpr int MAX_SELECTOR_TEXT = 4096;
static constexpr int MAX_EDITS = 64;

static const char *INLINE_PREFIX = "inline:";

// ---- The page's sheets, scanned when a command needs them ----

namespace {

class SheetSet {
public:
	struct Scan {
		CdpTextIndex index;
		CssStyleSheetData data;
		Vector<CdpStyleBlock> blocks;
		CssStyleSheetData keyframe_data; // the parse the keyframes come from
		Vector<CdpKeyframeBlock> keyframes;
		explicit Scan(const String &p_text) :
				index(p_text) {}
	};

private:
	Vector<CdpSheet> sheets;
	LocalVector<Scan *> scans;

public:
	explicit SheetSet(CdpPage &p_page) {
		p_page.get_sheets(sheets);
		scans.resize(sheets.size());
		for (uint32_t i = 0; i < scans.size(); i++) {
			scans[i] = nullptr;
		}
	}
	~SheetSet() {
		for (Scan *s : scans) {
			if (s) {
				memdelete(s);
			}
		}
	}
	int size() const { return sheets.size(); }
	const CdpSheet &get(int p_index) const { return sheets[p_index]; }
	int find_key(const String &p_key) const {
		for (int i = 0; i < sheets.size(); i++) {
			if (sheets[i].key == p_key) {
				return i;
			}
		}
		return -1;
	}
	int find(CdpSheet::Kind p_kind, const String &p_file, int p_style_index) const {
		for (int i = 0; i < sheets.size(); i++) {
			const CdpSheet &s = sheets[i];
			if (s.kind == p_kind && s.file == p_file && (p_kind != CdpSheet::SHEET_STYLE || s.style_index == p_style_index)) {
				return i;
			}
		}
		return -1;
	}
	Scan &scan(int p_index) {
		if (!scans[p_index]) {
			Scan *s = memnew(Scan(sheets[p_index].text));
			cdp_scan_blocks(sheets[p_index].text, s->data, s->blocks);
			cdp_scan_keyframes(sheets[p_index].text, s->keyframe_data, s->keyframes);
			scans[p_index] = s;
		}
		return *scans[p_index];
	}
};

// What a style sheet id names: a sheet of the page, or the style attribute of an element.
struct Target {
	bool is_inline = false;
	int sheet = -1;
	NodeId node = INVALID_NODE;
	String text; // The sheet's text, or the attribute's value.
	String file;
	int base = 0;
};

} // namespace

static Dom *_dom_of(CdpSession &p_session) {
	HtmlView *view = p_session.get_page()->get_view();
	return view ? &view->get_dom() : nullptr;
}

static bool _element_param(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response) {
	if (!cdp_node_param(p_session, p_params, r_node, r_response)) {
		return false;
	}
	if (_dom_of(p_session)->get(r_node).type != NODE_ELEMENT) {
		r_response.fail(CDP_ERROR_SERVER, "Node is not an Element");
		return false;
	}
	return true;
}

// Resolves a style sheet id from a client. Fails with the error Chrome gives for an id it does not know.
static bool _resolve_target(CdpSession &p_session, SheetSet &p_sheets, const Variant &p_id, Target &r_target, CdpResponse &r_response, bool p_allow_inline = true) {
	if (p_id.get_type() != Variant::STRING) {
		r_response.fail_params("styleSheetId must be a string");
		return false;
	}
	const String id = p_id;
	if (id.begins_with(INLINE_PREFIX)) {
		const String number = id.substr(String(INLINE_PREFIX).length());
		NodeId node = INVALID_NODE;
		Dom *dom = _dom_of(p_session);
		if (!p_allow_inline || !number.is_valid_int() || !dom || !p_session.get_page()->id_to_node(number.to_int(), node) || !dom->is_alive(node) || dom->get(node).type != NODE_ELEMENT) {
			r_response.fail(CDP_ERROR_SERVER, "No style sheet with given id found");
			return false;
		}
		String value;
		bool has = false;
		if (!p_session.get_page()->get_inline_style(node, value, has)) {
			r_response.fail(CDP_ERROR_SERVER, "The element's style attribute is not in the page's source.");
			return false;
		}
		r_target.is_inline = true;
		r_target.node = node;
		r_target.text = value;
		return true;
	}
	String key;
	if (!p_session.get_server()->get_css().find_key(id, key)) {
		r_response.fail(CDP_ERROR_SERVER, "No style sheet with given id found");
		return false;
	}
	const int index = p_sheets.find_key(key);
	if (index < 0) {
		r_response.fail(CDP_ERROR_SERVER, "No style sheet with given id found");
		return false;
	}
	const CdpSheet &sheet = p_sheets.get(index);
	r_target.sheet = index;
	r_target.text = sheet.text;
	r_target.file = sheet.file;
	r_target.base = sheet.base;
	return true;
}

static bool _check_editable(const Target &p_target, const SheetSet &p_sheets, CdpResponse &r_response) {
	if (!p_target.is_inline && !p_sheets.get(p_target.sheet).editable) {
		r_response.fail(CDP_ERROR_SERVER, p_sheets.get(p_target.sheet).kind == CdpSheet::SHEET_USER_AGENT ? "The user agent stylesheet cannot be edited." : "This stylesheet cannot be edited.");
		return false;
	}
	return true;
}

// ---- Rules ----

static String _text_of(const String &p_text, int p_begin, int p_end) {
	return p_text.substr(p_begin, p_end - p_begin);
}

static Array _selector_texts(const String &p_css, const SourceSpan &p_selector, Vector<SourceSpan> &r_spans) {
	cdp_split_selectors(p_css, p_selector.begin, p_selector.end, r_spans);
	Array out;
	for (const SourceSpan &s : r_spans) {
		Dictionary d;
		d["text"] = _text_of(p_css, s.begin, s.end);
		out.push_back(d);
	}
	return out;
}

static Dictionary _selector_list(const CdpTextIndex &p_index, const SourceSpan &p_selector, Vector<SourceSpan> &r_spans) {
	Dictionary list;
	list["selectors"] = _selector_texts(p_index.get_text(), p_selector, r_spans);
	list["text"] = _text_of(p_index.get_text(), p_selector.begin, p_selector.end);
	list["range"] = p_index.range(p_selector.begin, p_selector.end);
	return list;
}

static Array _media_list(const String &p_css, const CssStyleSheetData &p_data, const CdpStyleBlock &p_block) {
	Array media;
	for (int m : p_block.media) {
		Dictionary d;
		d["text"] = CssSourceScanner::get_prelude_text(p_css, p_data.rules[m]);
		d["source"] = "mediaRule";
		media.push_back(d);
	}
	return media;
}

// The rule (CSSRule) of a style block of a sheet.
static Dictionary _build_block_rule(const String &p_sheet_id, SheetSet::Scan &p_scan, const CdpStyleBlock &p_block, Vector<SourceSpan> &r_selector_spans) {
	const String &css = p_scan.index.get_text();
	const CssRule &rule = p_scan.data.rules[p_block.rule];
	Vector<DisabledDeclaration> disabled;
	CssSourcePatcher::find_disabled_declarations(css, p_scan.data, p_block.rule, disabled);
	Dictionary r;
	r["styleSheetId"] = p_sheet_id;
	r["selectorList"] = _selector_list(p_scan.index, p_block.selector, r_selector_spans);
	r["origin"] = "regular";
	r["style"] = cdp_build_style(p_sheet_id, p_scan.index, p_block.content_begin, p_block.content_end, rule.declarations, disabled);
	const Array media = _media_list(css, p_scan.data, p_block);
	if (!media.is_empty()) {
		r["media"] = media;
	}
	return r;
}

static const CdpStyleBlock *_find_block(const SheetSet::Scan &p_scan, int p_rule) {
	for (const CdpStyleBlock &b : p_scan.blocks) {
		if (b.rule == p_rule) {
			return &b;
		}
	}
	return nullptr;
}

// The style of a keyframe: its declarations, with the switched-off ones the text has as comments.
static Dictionary _keyframe_style(const String &p_sheet_id, SheetSet::Scan &p_scan, const CdpKeyframeBlock &p_block) {
	const String &css = p_scan.index.get_text();
	Vector<DisabledDeclaration> disabled;
	CssSourcePatcher::find_disabled_declarations_in_list(css.substr(p_block.content_begin, p_block.content_end - p_block.content_begin), disabled);
	for (DisabledDeclaration &d : disabled) {
		d.begin += p_block.content_begin;
		d.end += p_block.content_begin;
	}
	return cdp_build_style(p_sheet_id, p_scan.index, p_block.content_begin, p_block.content_end, p_scan.keyframe_data.rules[p_block.rule].at().keyframes[p_block.frame].declarations, disabled);
}

static Dictionary _value_of(const CdpTextIndex &p_index, const SourceSpan &p_span) {
	Dictionary v;
	v["text"] = _text_of(p_index.get_text(), p_span.begin, p_span.end);
	v["range"] = p_index.range(p_span.begin, p_span.end);
	return v;
}

// The @keyframes rule (CSSKeyframesRule) the rule of a sheet is.
static Dictionary _build_keyframes_rule(const String &p_sheet_id, SheetSet::Scan &p_scan, int p_rule) {
	Dictionary name;
	name["text"] = String(p_scan.keyframe_data.rules[p_rule].at().name);
	Array frames;
	for (const CdpKeyframeBlock &b : p_scan.keyframes) {
		if (b.rule != p_rule) {
			continue;
		}
		Dictionary frame;
		frame["styleSheetId"] = p_sheet_id;
		frame["origin"] = "regular";
		frame["keyText"] = _value_of(p_scan.index, b.key);
		frame["style"] = _keyframe_style(p_sheet_id, p_scan, b);
		frames.push_back(frame);
	}
	Dictionary r;
	r["animationName"] = name;
	r["keyframes"] = frames;
	return r;
}

// The @keyframes rules the element's animation-name asks for; of two with one name the later one in the cascade's order is the one in use.
static Array _keyframes_rules_for(CdpSession &p_session, SheetSet &p_sheets, NodeId p_node) {
	Array out;
	HtmlView *view = p_session.get_page()->get_view();
	const Ref<HtmlElement> element = view ? view->get_element_handle(p_node) : Ref<HtmlElement>();
	if (element.is_null() || !element->is_valid()) {
		return out;
	}
	HashSet<String> seen;
	for (const String &raw : view->get_computed_style(element, "animation-name").split(",")) {
		String name = raw.strip_edges();
		if (name.length() >= 2 && (name[0] == '"' || name[0] == '\'') && name[name.length() - 1] == name[0]) {
			name = name.substr(1, name.length() - 2);
		}
		if (name.is_empty() || name == "none" || seen.has(name)) {
			continue;
		}
		seen.insert(name);
		for (int i = p_sheets.size() - 1; i >= 0; i--) {
			if (p_sheets.get(i).kind == CdpSheet::SHEET_USER_AGENT) {
				continue;
			}
			SheetSet::Scan &scan = p_sheets.scan(i);
			int found = -1;
			for (int r = scan.keyframe_data.rules.size() - 1; r >= 0; r--) {
				if (scan.keyframe_data.rules[r].type == CSS_RULE_KEYFRAMES && String(scan.keyframe_data.rules[r].at().name) == name) {
					found = r;
					break;
				}
			}
			if (found >= 0) {
				out.push_back(_build_keyframes_rule(p_session.get_server()->get_css().get_id(p_sheets.get(i).key), scan, found));
				break;
			}
		}
	}
	return out;
}

// Which of the selectors of a list ({text} each) the element matches.
static Array _matching_selectors(CdpSession &p_session, const Array &p_selectors, NodeId p_node) {
	Dom *dom = _dom_of(p_session);
	Array matching;
	for (int i = 0; i < p_selectors.size(); i++) {
		SelectorList list;
		const String text = Dictionary(p_selectors[i]).get("text", String());
		if (!dom || !css_parse_selector_list(text, list) || css_selector_list_matches(list, *dom, p_node, p_node)) {
			matching.push_back(i);
		}
	}
	return matching;
}

// The rule a Styles pane section lists, as a RuleMatch (`rule`, `matchingSelectors`) for the element p_node it applies to, or an empty
// dictionary when the rule has no place in the protocol's list.
static Dictionary _rule_match(CdpSession &p_session, SheetSet &p_sheets, const Dictionary &p_rule, NodeId p_node) {
	const String kind = p_rule.get("kind", String());
	const String selector = p_rule.get("selector", String());
	Dictionary match;
	Dictionary rule;
	Array matching;
	if (kind == "ua") {
		Vector<SourceSpan> spans;
		cdp_split_selectors(selector, 0, selector.length(), spans);
		Array selectors;
		for (const SourceSpan &s : spans) {
			Dictionary one;
			one["text"] = _text_of(selector, s.begin, s.end);
			selectors.push_back(one);
		}
		Dictionary list;
		list["selectors"] = selectors;
		list["text"] = selector;
		rule["selectorList"] = list;
		rule["origin"] = "user-agent";
		rule["style"] = cdp_build_plain_style(p_rule.get("decls", Array()));
		match["rule"] = rule;
		match["matchingSelectors"] = _matching_selectors(p_session, selectors, p_node);
		return match;
	}
	const CdpSheet::Kind sheet_kind = kind == "style" ? CdpSheet::SHEET_STYLE : CdpSheet::SHEET_FILE;
	const int index = p_sheets.find(sheet_kind, p_rule.get("file", String()), p_rule.get("style_index", -1));
	bool located = false;
	Vector<SourceSpan> spans;
	if (index >= 0) {
		SheetSet::Scan &scan = p_sheets.scan(index);
		StyleTarget target;
		target.selector = selector;
		target.rule_index = p_rule.get("rule_index", -1);
		const int rule_index = StylePatch::locate_rule(scan.index.get_text(), scan.data, target);
		const CdpStyleBlock *block = rule_index >= 0 ? _find_block(scan, rule_index) : nullptr;
		if (block) {
			rule = _build_block_rule(p_session.get_server()->get_css().get_id(p_sheets.get(index).key), scan, *block, spans);
			located = true;
			matching = _matching_selectors(p_session, Dictionary(rule["selectorList"])["selectors"], p_node);
		}
	}
	if (!located) {
		// A rule the sheet's text no longer has where the page says: listed with what the page knows, not editable.
		Dictionary list;
		Array selectors;
		Dictionary one;
		one["text"] = selector;
		selectors.push_back(one);
		list["selectors"] = selectors;
		list["text"] = selector;
		rule["selectorList"] = list;
		rule["origin"] = "regular";
		rule["style"] = cdp_build_plain_style(p_rule.get("decls", Array()));
		matching.push_back(0);
	}
	match["rule"] = rule;
	match["matchingSelectors"] = matching;
	return match;
}

// The style of an element's style attribute (CSSStyle), editable when the attribute is in the page's source.
static Dictionary _inline_style(CdpSession &p_session, NodeId p_node) {
	String value;
	bool has = false;
	const bool known = p_session.get_page()->get_inline_style(p_node, value, has);
	Dictionary style;
	if (!known) {
		Dom *dom = _dom_of(p_session);
		const String *attribute = dom ? dom->get_attribute(p_node, StringName("style")) : nullptr;
		value = attribute ? *attribute : String();
	}
	CdpTextIndex index(value);
	Vector<CssDeclaration> declarations;
	CssSourceScanner::scan_declaration_list(value, declarations);
	Vector<DisabledDeclaration> disabled;
	CssSourcePatcher::find_disabled_declarations_in_list(value, disabled);
	const String id = known ? vformat("%s%d", INLINE_PREFIX, p_session.get_page()->node_to_id(p_node)) : String();
	style = cdp_build_style(id, index, 0, value.length(), declarations, disabled);
	if (!known) {
		// Without an id the client reads the text from the properties, which have none: give it the whole text.
		style["cssText"] = value;
	}
	return style;
}

// The rules of a section in the order the protocol lists them (the weakest first), and the style attribute and the presentational
// attributes' declarations, which the protocol lists apart.
static void _section_rules(CdpSession &p_session, SheetSet &p_sheets, const Dictionary &p_section, NodeId p_node, Array &r_matched, Array &r_attributes) {
	const Array rules = p_section.get("rules", Array());
	for (int i = rules.size() - 1; i >= 0; i--) {
		const Dictionary rule = rules[i];
		const String kind = rule.get("kind", String());
		if (kind == "inline") {
			continue;
		}
		if (kind == "ua" && String(rule.get("selector", String())).is_empty()) {
			for (const Variant &d : Array(rule.get("decls", Array()))) {
				r_attributes.push_back(d);
			}
			continue;
		}
		const Dictionary match = _rule_match(p_session, p_sheets, rule, p_node);
		if (!match.is_empty()) {
			r_matched.push_back(match);
		}
	}
}

static void _get_matched_styles_for_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_element_param(p_session, p_params, node, r_response)) {
		return;
	}
	CdpPage *page = p_session.get_page();
	Dom *dom = _dom_of(p_session);
	SheetSet sheets(*page);
	const Array sections = page->get_style_sections(node);
	Array matched, attributes;
	if (!sections.is_empty()) {
		_section_rules(p_session, sheets, sections[0], node, matched, attributes);
	}
	r_response.result["inlineStyle"] = _inline_style(p_session, node);
	if (!attributes.is_empty()) {
		r_response.result["attributesStyle"] = cdp_build_plain_style(attributes);
	}
	r_response.result["matchedCSSRules"] = matched;
	r_response.result["pseudoElements"] = Array();
	// One entry for every ancestor element, nearest first: the client pairs them with its own chain of parents.
	Array inherited;
	int depth = 0;
	for (NodeId a = dom->get(node).parent; a != INVALID_NODE && depth < 64; a = dom->get(a).parent) {
		if (dom->get(a).type != NODE_ELEMENT) {
			continue;
		}
		depth++;
		Dictionary entry;
		Array rules, ignored;
		for (int i = 1; i < sections.size(); i++) {
			const Dictionary section = sections[i];
			if (int64_t(section.get("node", -1)) == (int64_t)a) {
				_section_rules(p_session, sheets, section, a, rules, ignored);
			}
		}
		String value;
		bool has = false;
		if (page->get_inline_style(a, value, has) && has && !value.strip_edges().is_empty()) {
			entry["inlineStyle"] = _inline_style(p_session, a);
		}
		entry["matchedCSSRules"] = rules;
		inherited.push_back(entry);
	}
	r_response.result["inherited"] = inherited;
	r_response.result["inheritedPseudoElements"] = Array();
	r_response.result["cssKeyframesRules"] = _keyframes_rules_for(p_session, sheets, node);
}

static void _get_inline_styles_for_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_element_param(p_session, p_params, node, r_response)) {
		return;
	}
	r_response.result["inlineStyle"] = _inline_style(p_session, node);
	SheetSet sheets(*p_session.get_page());
	const Array sections = p_session.get_page()->get_style_sections(node);
	Array matched, attributes;
	if (!sections.is_empty()) {
		_section_rules(p_session, sheets, sections[0], node, matched, attributes);
	}
	if (!attributes.is_empty()) {
		r_response.result["attributesStyle"] = cdp_build_plain_style(attributes);
	}
}

static void _get_computed_style_for_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_element_param(p_session, p_params, node, r_response)) {
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	const Dictionary computed = view->get_computed_styles(view->get_element_handle(node));
	Array out;
	LocalVector<String> names;
	for (const KeyValue<Variant, Variant> &kv : computed) {
		names.push_back(kv.key);
	}
	names.sort();
	for (const String &name : names) {
		Dictionary d;
		d["name"] = name;
		d["value"] = computed[name];
		out.push_back(d);
	}
	r_response.result["computedStyle"] = out;
}

// ---- Sheets ----

static void _get_style_sheet_text(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	SheetSet sheets(*p_session.get_page());
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response)) {
		return;
	}
	r_response.result["text"] = target.text;
}

static void _collect_class_names(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	SheetSet sheets(*p_session.get_page());
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response, false)) {
		return;
	}
	Array names;
	HashSet<String> seen;
	SheetSet::Scan &scan = sheets.scan(target.sheet);
	for (const CdpStyleBlock &b : scan.blocks) {
		const String selector = _text_of(target.text, b.selector.begin, b.selector.end);
		for (int i = 0; i < selector.length() && names.size() < 4096; i++) {
			if (selector[i] != '.') {
				continue;
			}
			int j = i + 1;
			while (j < selector.length() && (is_ascii_alphanumeric_char(selector[j]) || selector[j] == '-' || selector[j] == '_' || selector[j] > 127)) {
				j++;
			}
			const String name = selector.substr(i + 1, j - i - 1);
			if (!name.is_empty() && !seen.has(name)) {
				seen.insert(name);
				names.push_back(name);
			}
		}
	}
	r_response.result["classNames"] = names;
}

// ---- Edits ----

namespace {

// DevTools writes a style's declarations back with no space around them (`a {color: red;}`), which would squeeze a rule written as
// `a { color: red; }`. A text that has no whitespace at its ends keeps the whitespace the block's content had.
String _keep_outer_whitespace(const String &p_old, const String &p_new) {
	if (p_new.is_empty() || p_old.is_empty()) {
		return p_new;
	}
	int old_begin = 0;
	while (old_begin < p_old.length() && is_whitespace(p_old[old_begin])) {
		old_begin++;
	}
	int old_end = p_old.length();
	while (old_end > old_begin && is_whitespace(p_old[old_end - 1])) {
		old_end--;
	}
	String text = p_new;
	if (!is_whitespace(text[0])) {
		text = p_old.substr(0, old_begin) + text;
	}
	if (!is_whitespace(text[text.length() - 1])) {
		text = text + p_old.substr(old_end);
	}
	return text;
}

// The edit that turns p_old into p_new: what both begin and end with is left alone, so a file is changed where the text changed.
SourceEdit _minimal_edit(const String &p_old, const String &p_new, int p_offset) {
	const int old_length = p_old.length(), new_length = p_new.length();
	int prefix = 0;
	while (prefix < old_length && prefix < new_length && p_old[prefix] == p_new[prefix]) {
		prefix++;
	}
	int suffix = 0;
	while (suffix < old_length - prefix && suffix < new_length - prefix && p_old[old_length - 1 - suffix] == p_new[new_length - 1 - suffix]) {
		suffix++;
	}
	return SourceEdit(p_offset + prefix, p_offset + old_length - suffix, p_new.substr(prefix, new_length - prefix - suffix));
}

struct PendingEdit {
	Target target;
	int begin = 0; // In the target's text.
	int end = 0;
	String text; // What the range holds afterwards.
	int delta = 0;
};

} // namespace

static void _add_file_edit(Vector<CdpFileEdit> &r_edits, const String &p_file, const SourceEdit &p_edit) {
	for (int i = 0; i < r_edits.size(); i++) {
		if (r_edits[i].file == p_file) {
			r_edits.write[i].edits.push_back(p_edit);
			return;
		}
	}
	CdpFileEdit e;
	e.file = p_file;
	e.edits.push_back(p_edit);
	r_edits.push_back(e);
}

static bool _contains_style_end(const String &p_text) {
	return p_text.to_lower().contains("</style");
}

// An edit of a sheet's own text, as a patch of the file the sheet is in. False with the reason when the new text cannot be written there: in a
// <style> element a `</style` ends the element and starts markup, and anywhere the new text must not run into the text around it into a
// comment or an escape (a `/` before a `*`, a backslash before a brace).
static bool _add_sheet_edit(CdpPage *p_page, bool p_in_style_element, Vector<CdpFileEdit> &r_edits, const String &p_file, const SourceEdit &p_edit, String &r_error) {
	if (p_in_style_element && _contains_style_end(p_edit.replacement)) {
		r_error = "The text cannot be written inside a <style> element.";
		return false;
	}
	if (cdp_edit_joins_badly(p_page->get_file_text(p_file), p_edit.begin, p_edit.end, p_edit.replacement)) {
		r_error = "The text would join the text around it into a comment or an escape.";
		return false;
	}
	_add_file_edit(r_edits, p_file, p_edit);
	return true;
}

static bool _read_text_param(const Dictionary &p_params, const char *p_name, int p_limit, String &r_text, CdpResponse &r_response) {
	const Variant *v = p_params.getptr(p_name);
	if (!v || v->get_type() != Variant::STRING) {
		r_response.fail_params(vformat("%s must be a string", p_name));
		return false;
	}
	r_text = *v;
	if (r_text.length() > p_limit) {
		r_response.fail(CDP_ERROR_SERVER, vformat("The text is too long (the limit is %d characters).", p_limit));
		return false;
	}
	return true;
}

static void _set_style_texts(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *edits_value = p_params.getptr("edits");
	if (!edits_value || edits_value->get_type() != Variant::ARRAY) {
		r_response.fail_params("edits must be an array");
		return;
	}
	const Array edits = *edits_value;
	if (edits.size() > MAX_EDITS) {
		r_response.fail_params("Too many edits");
		return;
	}
	CdpPage *page = p_session.get_page();
	SheetSet sheets(*page);
	LocalVector<PendingEdit> pending;
	for (const Variant &v : edits) {
		if (v.get_type() != Variant::DICTIONARY) {
			r_response.fail_params("Each edit must be an object");
			return;
		}
		const Dictionary edit = v;
		PendingEdit pe;
		if (!_resolve_target(p_session, sheets, edit.getptr("styleSheetId") ? *edit.getptr("styleSheetId") : Variant(), pe.target, r_response) || !_check_editable(pe.target, sheets, r_response)) {
			return;
		}
		int64_t sl = 0, sc = 0, el = 0, ec = 0;
		if (!cdp_read_range(edit.getptr("range") ? *edit.getptr("range") : Variant(), sl, sc, el, ec)) {
			r_response.fail_params("range must have startLine, startColumn, endLine and endColumn");
			return;
		}
		if (!_read_text_param(edit, "text", MAX_STYLE_TEXT, pe.text, r_response)) {
			return;
		}
		CdpTextIndex index(pe.target.text);
		pe.begin = index.offset_at(sl, sc);
		pe.end = index.offset_at(el, ec);
		if (pe.begin < 0 || pe.end < pe.begin) {
			r_response.fail(CDP_ERROR_SERVER, "The range is outside the text of the style sheet.");
			return;
		}
		// The range must be a style the text has now: a client that edits from an older copy is refused, not applied somewhere else.
		bool found = false;
		if (pe.target.is_inline) {
			found = pe.begin == 0 && pe.end == pe.target.text.length();
		} else {
			for (const CdpStyleBlock &b : sheets.scan(pe.target.sheet).blocks) {
				if (b.content_begin == pe.begin && b.content_end == pe.end) {
					found = true;
					break;
				}
			}
			for (const CdpKeyframeBlock &b : sheets.scan(pe.target.sheet).keyframes) {
				if (b.content_begin == pe.begin && b.content_end == pe.end) {
					found = true;
					break;
				}
			}
		}
		if (!found) {
			r_response.fail(CDP_ERROR_SERVER, "The range is not a style of the style sheet as it is now: it changed since the client read it.");
			return;
		}
		if (!cdp_is_safe_css(pe.text, true)) {
			r_response.fail(CDP_ERROR_SERVER, "The text is not a valid list of declarations.");
			return;
		}
		pe.delta = pe.text.length() - (pe.end - pe.begin);
		for (const PendingEdit &other : pending) {
			if (other.target.is_inline == pe.target.is_inline && other.target.sheet == pe.target.sheet && other.target.node == pe.target.node && other.begin == pe.begin) {
				r_response.fail(CDP_ERROR_SERVER, "Two edits are for the same style.");
				return;
			}
		}
		pending.push_back(pe);
	}
	if (pending.is_empty()) {
		r_response.result["styles"] = Array();
		return;
	}
	Vector<CdpFileEdit> file_edits;
	for (const PendingEdit &pe : pending) {
		if (pe.target.is_inline) {
			CdpFileEdit fe;
			String error;
			if (!page->make_inline_style_edit(pe.target.node, pe.text, fe, error)) {
				r_response.fail(CDP_ERROR_SERVER, error);
				return;
			}
			for (const SourceEdit &e : fe.edits) {
				_add_file_edit(file_edits, fe.file, e);
			}
		} else {
			const String old_content = pe.target.text.substr(pe.begin, pe.end - pe.begin);
			if (old_content != pe.text) {
				String edit_error;
				if (!_add_sheet_edit(page, sheets.get(pe.target.sheet).kind == CdpSheet::SHEET_STYLE, file_edits, pe.target.file, _minimal_edit(old_content, _keep_outer_whitespace(old_content, pe.text), pe.target.base + pe.begin), edit_error)) {
					r_response.fail(CDP_ERROR_SERVER, edit_error);
					return;
				}
			}
		}
	}
	if (!file_edits.is_empty()) {
		const String error = page->apply_file_edits(file_edits, "Edit style in DevTools", p_session.get_connection_id());
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
	// The styles as they are now, in the order the edits came.
	SheetSet after(*page);
	Array styles;
	for (const PendingEdit &pe : pending) {
		if (pe.target.is_inline) {
			styles.push_back(_inline_style(p_session, pe.target.node));
			continue;
		}
		int begin = pe.begin;
		for (const PendingEdit &other : pending) {
			if (!other.target.is_inline && other.target.sheet == pe.target.sheet && other.begin < pe.begin) {
				begin += other.delta;
			}
		}
		const int index = after.find_key(sheets.get(pe.target.sheet).key);
		const CdpStyleBlock *block = nullptr;
		bool found_keyframe = false;
		if (index >= 0) {
			for (const CdpStyleBlock &b : after.scan(index).blocks) {
				if (b.content_begin == begin) {
					block = &b;
					break;
				}
			}
		}
		if (!block && index >= 0) {
			for (const CdpKeyframeBlock &b : after.scan(index).keyframes) {
				if (b.content_begin == begin) {
					styles.push_back(_keyframe_style(p_session.get_server()->get_css().get_id(after.get(index).key), after.scan(index), b));
					found_keyframe = true;
					break;
				}
			}
		}
		if (found_keyframe) {
			continue;
		}
		if (!block) {
			r_response.fail(CDP_ERROR_SERVER, "The style is not where it was expected after the edit.");
			return;
		}
		SheetSet::Scan &scan = after.scan(index);
		Vector<DisabledDeclaration> disabled;
		CssSourcePatcher::find_disabled_declarations(scan.index.get_text(), scan.data, block->rule, disabled);
		styles.push_back(cdp_build_style(p_session.get_server()->get_css().get_id(after.get(index).key), scan.index, block->content_begin, block->content_end, scan.data.rules[block->rule].declarations, disabled));
	}
	r_response.result["styles"] = styles;
}

static void _set_rule_selector(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	SheetSet sheets(*page);
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response, false) || !_check_editable(target, sheets, r_response)) {
		return;
	}
	int64_t sl = 0, sc = 0, el = 0, ec = 0;
	if (!cdp_read_range(p_params.getptr("range") ? *p_params.getptr("range") : Variant(), sl, sc, el, ec)) {
		r_response.fail_params("range must have startLine, startColumn, endLine and endColumn");
		return;
	}
	String selector;
	if (!_read_text_param(p_params, "selector", MAX_SELECTOR_TEXT, selector, r_response)) {
		return;
	}
	selector = selector.strip_edges();
	CdpTextIndex index(target.text);
	const int begin = index.offset_at(sl, sc), end = index.offset_at(el, ec);
	const CdpStyleBlock *block = nullptr;
	if (begin >= 0 && end >= begin) {
		for (const CdpStyleBlock &b : sheets.scan(target.sheet).blocks) {
			if (b.selector.begin == begin && b.selector.end == end) {
				block = &b;
				break;
			}
		}
	}
	if (!block) {
		r_response.fail(CDP_ERROR_SERVER, "The range is not the selector of a rule of the style sheet as it is now: it changed since the client read it.");
		return;
	}
	SelectorList parsed;
	if (selector.is_empty() || !cdp_is_safe_css(selector, false) || (!selector.contains_char('&') && !css_parse_selector_list(selector, parsed))) {
		r_response.fail(CDP_ERROR_SERVER, "Selector or media text is not valid.");
		return;
	}
	const String old_selector = target.text.substr(begin, end - begin);
	Vector<CdpFileEdit> file_edits;
	if (old_selector != selector) {
		String edit_error;
		if (!_add_sheet_edit(page, sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE, file_edits, target.file, _minimal_edit(old_selector, selector, target.base + begin), edit_error)) {
			r_response.fail(CDP_ERROR_SERVER, edit_error);
			return;
		}
		const String error = page->apply_file_edits(file_edits, "Edit selector in DevTools", p_session.get_connection_id());
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
	SheetSet after(*page);
	const int index_after = after.find_key(sheets.get(target.sheet).key);
	if (index_after >= 0) {
		SheetSet::Scan &scan = after.scan(index_after);
		for (const CdpStyleBlock &b : scan.blocks) {
			if (b.selector.begin == begin) {
				Vector<SourceSpan> spans;
				r_response.result["selectorList"] = _selector_list(scan.index, b.selector, spans);
				return;
			}
		}
	}
	r_response.fail(CDP_ERROR_SERVER, "The rule is not where it was expected after the edit.");
}

// A keyframe selector: a comma separated list of `from`, `to` and percentages from 0 to 100.
static bool _valid_key_text(const String &p_text) {
	if (p_text.is_empty() || p_text.length() > 256) {
		return false;
	}
	for (const String &part : p_text.split(",")) {
		const String one = part.strip_edges().to_lower();
		if (one == "from" || one == "to") {
			continue;
		}
		if (!one.ends_with("%")) {
			return false;
		}
		const String number = one.substr(0, one.length() - 1);
		if (number.is_empty() || !number.is_valid_float() || number.contains_char('e') || number.begins_with("+")) {
			return false;
		}
		const double v = number.to_float();
		if (v < 0.0 || v > 100.0) {
			return false;
		}
	}
	return true;
}

static void _set_keyframe_key(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	SheetSet sheets(*page);
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response, false) || !_check_editable(target, sheets, r_response)) {
		return;
	}
	int64_t sl = 0, sc = 0, el = 0, ec = 0;
	if (!cdp_read_range(p_params.getptr("range") ? *p_params.getptr("range") : Variant(), sl, sc, el, ec)) {
		r_response.fail_params("range must have startLine, startColumn, endLine and endColumn");
		return;
	}
	String key;
	if (!_read_text_param(p_params, "keyText", MAX_SELECTOR_TEXT, key, r_response)) {
		return;
	}
	key = key.strip_edges();
	CdpTextIndex index(target.text);
	const int begin = index.offset_at(sl, sc), end = index.offset_at(el, ec);
	const CdpKeyframeBlock *block = nullptr;
	if (begin >= 0 && end >= begin) {
		for (const CdpKeyframeBlock &b : sheets.scan(target.sheet).keyframes) {
			if (b.key.begin == begin && b.key.end == end) {
				block = &b;
				break;
			}
		}
	}
	if (!block) {
		r_response.fail(CDP_ERROR_SERVER, "The range is not the selector of a keyframe of the style sheet as it is now: it changed since the client read it.");
		return;
	}
	if (!_valid_key_text(key)) {
		r_response.fail(CDP_ERROR_SERVER, "Keyframe key text is not valid: it is from, to or a percentage from 0% to 100%, and a list of them separated by commas.");
		return;
	}
	const String old_key = target.text.substr(begin, end - begin);
	if (old_key != key) {
		Vector<CdpFileEdit> file_edits;
		String edit_error;
		if (!_add_sheet_edit(page, sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE, file_edits, target.file, _minimal_edit(old_key, key, target.base + begin), edit_error)) {
			r_response.fail(CDP_ERROR_SERVER, edit_error);
			return;
		}
		const String error = page->apply_file_edits(file_edits, "Edit keyframe key in DevTools", p_session.get_connection_id());
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
	SheetSet after(*page);
	const int index_after = after.find_key(sheets.get(target.sheet).key);
	if (index_after >= 0) {
		SheetSet::Scan &scan = after.scan(index_after);
		for (const CdpKeyframeBlock &b : scan.keyframes) {
			if (b.key.begin == begin) {
				r_response.result["keyText"] = _value_of(scan.index, b.key);
				return;
			}
		}
	}
	r_response.fail(CDP_ERROR_SERVER, "The keyframe is not where it was expected after the edit.");
}

// What the element's running animations and transitions are doing to it now: the animated properties and their values at this moment.
static void _get_animated_styles_for_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_element_param(p_session, p_params, node, r_response)) {
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	const Ref<HtmlElement> element = view ? view->get_element_handle(node) : Ref<HtmlElement>();
	if (element.is_null() || !element->is_valid()) {
		return;
	}
	Array animations;
	Array transitions;
	for (const AnimationSnapshot &a : view->get_animation_snapshots(true)) {
		if (a.node != node || a.kind == AnimationHandle::SCRIPT) {
			continue;
		}
		Array decls;
		for (const StringName &property : a.properties) {
			Dictionary d;
			d["property"] = String(property);
			d["value"] = view->get_computed_style(element, String(property));
			decls.push_back(d);
		}
		if (a.kind == AnimationHandle::CSS_ANIMATION) {
			Dictionary entry;
			entry["name"] = String(a.info.name);
			entry["style"] = cdp_build_plain_style(decls);
			animations.push_back(entry);
		} else {
			for (const Variant &d : decls) {
				transitions.push_back(d);
			}
		}
	}
	if (!animations.is_empty()) {
		r_response.result["animationStyles"] = animations;
	}
	if (!transitions.is_empty()) {
		r_response.result["transitionsStyle"] = cdp_build_plain_style(transitions);
	}
}

static void _add_rule(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	SheetSet sheets(*page);
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response, false) || !_check_editable(target, sheets, r_response)) {
		return;
	}
	String rule_text;
	if (!_read_text_param(p_params, "ruleText", MAX_STYLE_TEXT, rule_text, r_response)) {
		return;
	}
	int64_t sl = 0, sc = 0, el = 0, ec = 0;
	if (!cdp_read_range(p_params.getptr("location") ? *p_params.getptr("location") : Variant(), sl, sc, el, ec)) {
		r_response.fail_params("location must have startLine, startColumn, endLine and endColumn");
		return;
	}
	CdpTextIndex index(target.text);
	const int at = index.offset_at(sl, sc);
	if (at < 0) {
		r_response.fail(CDP_ERROR_SERVER, "The location is outside the text of the style sheet.");
		return;
	}
	// One style rule, as the rule text says, and nothing else with it.
	CssStyleSheetData parsed;
	Vector<CdpStyleBlock> parsed_blocks;
	cdp_scan_blocks(rule_text, parsed, parsed_blocks);
	if (!cdp_is_safe_css(rule_text, true) || parsed.top_level.size() != 1 || parsed_blocks.size() != 1 || parsed.rules[parsed.top_level[0]].type != CSS_RULE_STYLE || rule_text.strip_edges().is_empty() || (sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE && _contains_style_end(rule_text))) {
		r_response.fail(CDP_ERROR_SERVER, "The text is not exactly one style rule.");
		return;
	}
	{
		SheetSet::Scan &scan = sheets.scan(target.sheet);
		for (const CssRule &r : scan.data.rules) {
			if (r.span.is_valid() && r.span.begin < at && at < r.span.end) {
				r_response.fail(CDP_ERROR_SERVER, "A rule cannot be added inside another rule.");
				return;
			}
		}
	}
	// At the end of the sheet the rule is set apart from what comes before it as the editor's own Styles pane does.
	String prefix, suffix;
	if (at == target.text.length()) {
		// A client may bring its own line breaks (the DevTools frontend's rule text starts with two): they count as the separation.
		const int lead = rule_text.begins_with("\n\n") ? 2 : (rule_text.begins_with("\n") ? 1 : 0);
		const int trail = target.text.ends_with("\n\n") ? 2 : (target.text.ends_with("\n") ? 1 : 0);
		if (!target.text.strip_edges().is_empty()) {
			prefix = String("\n").repeat(MAX(0, 2 - lead - trail));
		}
		suffix = rule_text.ends_with("\n") ? String() : String("\n");
	}
	Vector<CdpFileEdit> file_edits;
	String edit_error;
	if (!_add_sheet_edit(page, sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE, file_edits, target.file, SourceEdit(target.base + at, target.base + at, prefix + rule_text + suffix), edit_error)) {
		r_response.fail(CDP_ERROR_SERVER, edit_error);
		return;
	}
	const String error = page->apply_file_edits(file_edits, "Add style rule in DevTools", p_session.get_connection_id());
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
		return;
	}
	SheetSet after(*page);
	const int index_after = after.find_key(sheets.get(target.sheet).key);
	if (index_after >= 0) {
		SheetSet::Scan &scan = after.scan(index_after);
		const int want = at + prefix.length() + parsed_blocks[0].selector.begin;
		for (const CdpStyleBlock &b : scan.blocks) {
			if (b.selector.begin == want) {
				Vector<SourceSpan> spans;
				r_response.result["rule"] = _build_block_rule(p_session.get_server()->get_css().get_id(after.get(index_after).key), scan, b, spans);
				return;
			}
		}
	}
	r_response.fail(CDP_ERROR_SERVER, "The rule is not where it was expected after the edit.");
}

static void _set_style_sheet_text(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	SheetSet sheets(*page);
	Target target;
	if (!_resolve_target(p_session, sheets, p_params.getptr("styleSheetId") ? *p_params.getptr("styleSheetId") : Variant(), target, r_response, false) || !_check_editable(target, sheets, r_response)) {
		return;
	}
	String text;
	if (!_read_text_param(p_params, "text", MAX_SHEET_TEXT, text, r_response)) {
		return;
	}
	if (text.contains_char(0) || (sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE && _contains_style_end(text))) {
		r_response.fail(CDP_ERROR_SERVER, "The text cannot be the content of this style sheet.");
		return;
	}
	if (text != target.text) {
		Vector<CdpFileEdit> file_edits;
		String edit_error;
		if (!_add_sheet_edit(page, sheets.get(target.sheet).kind == CdpSheet::SHEET_STYLE, file_edits, target.file, _minimal_edit(target.text, text, target.base), edit_error)) {
			r_response.fail(CDP_ERROR_SERVER, edit_error);
			return;
		}
		const String error = page->apply_file_edits(file_edits, "Edit style sheet in DevTools", p_session.get_connection_id());
		if (!error.is_empty()) {
			r_response.fail(CDP_ERROR_SERVER, error);
			return;
		}
	}
}

static void _create_style_sheet(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	// The page's own sheets are all there is to add a rule to: the one the screen's Styles pane would use.
	String key;
	SheetSet sheets(*p_session.get_page());
	if (!p_session.get_page()->get_new_rule_sheet(key) || sheets.find_key(key) < 0) {
		r_response.fail(CDP_ERROR_SERVER, "The page has no stylesheet to add the rule to: link a .css file or add a <style> element.");
		return;
	}
	r_response.result["styleSheetId"] = p_session.get_server()->get_css().get_id(key);
}

static void _unsupported(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.fail(CDP_ERROR_SERVER, "This kind of rule cannot be edited here.");
}

// ---- The panes' other questions, answered with what the page has ----

static void _force_pseudo_state(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_element_param(p_session, p_params, node, r_response)) {
		return;
	}
	const Variant *list = p_params.getptr("forcedPseudoClasses");
	if (!list || list->get_type() != Variant::ARRAY) {
		r_response.fail_params("forcedPseudoClasses must be an array");
		return;
	}
	bool hover = false, active = false, focus = false;
	for (const Variant &v : Array(*list)) {
		const String name = v.get_type() == Variant::STRING ? String(v) : String();
		hover = hover || name == "hover";
		active = active || name == "active";
		focus = focus || name == "focus";
	}
	p_session.get_page()->force_pseudo_state(node, hover, active, focus);
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

static void _get_media_queries(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.result["medias"] = Array(); // codespell:ignore medias (the protocol's own key)
}

static void _get_layers(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	Dictionary root;
	root["name"] = "";
	root["order"] = 0;
	r_response.result["rootLayer"] = root;
}

static void _get_environment_variables(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.result["environmentVariables"] = Dictionary();
}

static void _take_computed_style_updates(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.result["nodeIds"] = Array();
}

static void _css_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("CSS", true);
	p_session.get_server()->get_css().announce(p_session);
}

static void _css_disable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("CSS", false);
}

// ---- What the clients are told about the sheets ----

String CdpCssState::get_id(const String &p_key) {
	HashMap<String, String>::ConstIterator it = id_by_key.find(p_key);
	if (it) {
		return it->value;
	}
	const String id = vformat("%d", next_id++);
	id_by_key[p_key] = id;
	key_by_id[id] = p_key;
	return id;
}

bool CdpCssState::find_key(const String &p_id, String &r_key) const {
	HashMap<String, String>::ConstIterator it = key_by_id.find(p_id);
	if (!it) {
		return false;
	}
	r_key = it->value;
	return true;
}

void CdpCssState::reset() {
	id_by_key.clear();
	key_by_id.clear();
	told.clear();
	next_id = 1;
}

String CdpCssState::_signature(CdpPage &p_page, const CdpSheet &p_sheet) {
	return vformat("%d:%d:%d|%s", p_sheet.start_line, p_sheet.start_column, p_sheet.owner == INVALID_NODE ? 0 : p_page.node_to_id(p_sheet.owner), p_sheet.text);
}

static String _file_url(const String &p_path) {
	return p_path.is_empty() ? String() : "file://" + ProjectSettings::get_singleton()->globalize_path(p_path);
}

Dictionary CdpCssState::make_header(CdpPage &p_page, const CdpServer &p_server, const CdpSheet &p_sheet) {
	CdpTextIndex index(p_sheet.text);
	Dictionary h;
	h["styleSheetId"] = get_id(p_sheet.key);
	h["frameId"] = p_server.get_target_id();
	h["sourceURL"] = p_sheet.kind == CdpSheet::SHEET_USER_AGENT ? String() : _file_url(p_sheet.file);
	h["origin"] = p_sheet.kind == CdpSheet::SHEET_USER_AGENT ? "user-agent" : "regular";
	h["title"] = "";
	if (p_sheet.owner != INVALID_NODE) {
		h["ownerNode"] = p_page.node_to_id(p_sheet.owner);
	}
	h["disabled"] = false;
	h["isInline"] = p_sheet.kind == CdpSheet::SHEET_STYLE;
	h["isMutable"] = false;
	h["isConstructed"] = false;
	h["startLine"] = p_sheet.start_line;
	h["startColumn"] = p_sheet.start_column;
	h["length"] = index.utf16_length();
	int end_line = 0, end_column = 0;
	index.position(p_sheet.text.length(), end_line, end_column);
	h["endLine"] = end_line;
	h["endColumn"] = end_column;
	return h;
}

void CdpCssState::announce(CdpSession &p_session) {
	Vector<CdpSheet> sheets;
	p_session.get_page()->get_sheets(sheets);
	told.clear();
	for (const CdpSheet &s : sheets) {
		Dictionary params;
		params["header"] = make_header(*p_session.get_page(), *p_session.get_server(), s);
		p_session.send_event("CSS.styleSheetAdded", params);
		told[s.key] = _signature(*p_session.get_page(), s);
	}
}

void CdpCssState::sync(CdpServer &p_server, CdpPage &p_page, uint32_t p_skip_connection) {
	bool any = false;
	p_server.for_each_session([&](CdpSession *p_session) {
		any = any || p_session->is_domain_enabled("CSS");
	});
	if (!any) {
		return;
	}
	Vector<CdpSheet> sheets;
	p_page.get_sheets(sheets);
	HashSet<String> present;
	for (const CdpSheet &s : sheets) {
		present.insert(s.key);
		const String signature = _signature(p_page, s);
		HashMap<String, String>::Iterator it = told.find(s.key);
		const bool added = !it;
		if (!added && it->value == signature) {
			continue;
		}
		told[s.key] = signature;
		Dictionary params;
		if (added) {
			params["header"] = make_header(p_page, p_server, s);
		} else {
			params["styleSheetId"] = get_id(s.key);
		}
		p_server.for_each_session([&](CdpSession *p_session) {
			if (added || p_session->get_connection_id() != p_skip_connection) {
				p_session->send_event(added ? "CSS.styleSheetAdded" : "CSS.styleSheetChanged", params);
			}
		});
	}
	LocalVector<String> gone;
	for (const KeyValue<String, String> &kv : told) {
		if (!present.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (const String &key : gone) {
		told.erase(key);
		Dictionary params;
		params["styleSheetId"] = get_id(key);
		p_server.for_each_session([&](CdpSession *p_session) {
			p_session->send_event("CSS.styleSheetRemoved", params);
		});
	}
}

void cdp_register_css(CdpMethodTable &r_methods) {
	r_methods["CSS.enable"] = _css_enable;
	r_methods["CSS.disable"] = _css_disable;
	r_methods["CSS.getMatchedStylesForNode"] = _get_matched_styles_for_node;
	r_methods["CSS.getInlineStylesForNode"] = _get_inline_styles_for_node;
	r_methods["CSS.getComputedStyleForNode"] = _get_computed_style_for_node;
	r_methods["CSS.getStyleSheetText"] = _get_style_sheet_text;
	r_methods["CSS.collectClassNames"] = _collect_class_names;
	r_methods["CSS.setStyleTexts"] = _set_style_texts;
	r_methods["CSS.setRuleSelector"] = _set_rule_selector;
	r_methods["CSS.addRule"] = _add_rule;
	r_methods["CSS.setStyleSheetText"] = _set_style_sheet_text;
	r_methods["CSS.createStyleSheet"] = _create_style_sheet;
	r_methods["CSS.forcePseudoState"] = _force_pseudo_state;
	r_methods["CSS.getMediaQueries"] = _get_media_queries;
	r_methods["CSS.getLayersForNode"] = _get_layers;
	r_methods["CSS.getEnvironmentVariables"] = _get_environment_variables;
	r_methods["CSS.trackComputedStyleUpdatesForNode"] = _empty;
	r_methods["CSS.trackComputedStyleUpdates"] = _empty;
	r_methods["CSS.getAnimatedStylesForNode"] = _get_animated_styles_for_node;
	r_methods["CSS.takeComputedStyleUpdates"] = _take_computed_style_updates;
	r_methods["CSS.setLocalFontsEnabled"] = _empty;
	// Rules the page cannot write back: refused, so the client does not show an edit that is not there.
	r_methods["CSS.setKeyframeKey"] = _set_keyframe_key;
	r_methods["CSS.setMediaText"] = _unsupported;
	r_methods["CSS.setContainerQueryText"] = _unsupported;
	r_methods["CSS.setSupportsText"] = _unsupported;
	r_methods["CSS.setScopeText"] = _unsupported;
	r_methods["CSS.setNavigationText"] = _unsupported;
}

} // namespace HtmlUI
