/**************************************************************************/
/*  style_model.cpp                                                       */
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

#include "style_model.h"

#include "../style/css_lint.h"
#include "../style/css_values.h"

#include "core/templates/vector.h"

namespace HtmlUI {

namespace {

int kind_rank(const String &p_kind) {
	if (p_kind == "inline") {
		return 3;
	}
	return p_kind == "ua" ? 1 : 2;
}

struct SheetText {
	String css; // The sheet's text.
	int base = 0; // Where it starts in `coords`.
	String coords; // The file the line numbers are in.
	bool valid = false;
};

// The text of the sheet a rule is in: a .css file, or the content of a <style> element of the HTML file.
SheetText sheet_text_of(const String &p_kind, const String &p_file, int p_style_index, const StyleTextSource &p_text) {
	SheetText t;
	if (p_file.is_empty()) {
		return t;
	}
	if (p_kind == "link") {
		t.css = p_text.get_text(p_file);
		t.coords = t.css;
		t.valid = true;
	} else if (p_kind == "style") {
		const String html = p_text.get_text(p_file);
		const HtmlSourceTree tree = HtmlSourceTree::scan(html);
		Vector<int> elements;
		tree.get_elements(elements);
		int n = 0;
		for (int e : elements) {
			if (tree.get(e).tag == "style" && n++ == p_style_index && !tree.get(e).children.is_empty()) {
				const SourceSpan span = tree.get(tree.get(e).children[0]).span;
				t.css = html.substr(span.begin, span.end - span.begin);
				t.base = span.begin;
				t.coords = html;
				t.valid = true;
				break;
			}
		}
	}
	return t;
}

String file_of_entry(const Dictionary &p_entry, const String &p_kind, const String &p_html_file) {
	if (p_kind == "link") {
		const String sheet = p_entry.get("sheet_path", String());
		return sheet.is_empty() ? String(p_entry.get("file", String())) : sheet;
	}
	if (p_kind == "style" || p_kind == "inline") {
		const String file = p_entry.get("file", String());
		return file.is_empty() ? p_html_file : file;
	}
	return String();
}

Dictionary make_decl(const Dictionary &p_entry, bool p_editable) {
	Dictionary d;
	d["property"] = p_entry.get("property", String());
	d["value"] = p_entry.get("value", String());
	d["important"] = p_entry.get("important", false);
	d["overridden"] = p_entry.get("overridden", false);
	d["invalid"] = p_entry.get("invalid", false);
	d["invalid_reason"] = p_entry.get("invalid_reason", String());
	d["disabled"] = false;
	d["editable"] = p_editable;
	d["declaration_index"] = p_entry.get("declaration_index", -1);
	d["line"] = p_entry.get("line", 0);
	d["column"] = p_entry.get("column", 0);
	d["disabled_begin"] = -1;
	d["disabled_end"] = -1;
	return d;
}

Dictionary make_disabled_decl(const DisabledDeclaration &p_dd, int p_line, int p_column) {
	Dictionary d;
	d["property"] = p_dd.name;
	d["value"] = p_dd.value;
	d["important"] = p_dd.important;
	d["overridden"] = false;
	d["invalid"] = false;
	d["invalid_reason"] = String();
	d["disabled"] = true;
	d["editable"] = true;
	d["declaration_index"] = -1;
	d["line"] = p_line;
	d["column"] = p_column;
	d["disabled_begin"] = p_dd.begin;
	d["disabled_end"] = p_dd.end;
	return d;
}

struct RuleAcc {
	Dictionary rule;
	Vector<Dictionary> decls;
	int rank = 0;
	int64_t specificity = 0;
	int sheet_index = -1;
	int rule_index = -1;
};

// The element whose style attribute an "element.style" rule is: the selected element, or an ancestor of a section's.
struct InlineOwner {
	int element_offset = -1; // Where its start tag begins in the HTML file; -1 when not known (the rule is then not editable).
	String inline_value; // Its style attribute's text.
	bool known = false;
};

// An element.style rule with no declaration yet (the selected element has no style attribute, or one with nothing in it).
RuleAcc make_inline_rule(const String &p_html_file, const InlineOwner &p_owner, bool p_inherited, int p_node) {
	RuleAcc acc;
	Dictionary r;
	r["key"] = vformat("%sinline|-1|-1|-1|", p_inherited ? vformat("i%d|", p_node) : String());
	r["kind"] = "inline";
	r["selector"] = "element.style";
	r["file"] = p_html_file;
	r["style_index"] = -1;
	r["rule_index"] = -1;
	r["sheet_index"] = -1;
	r["inherited"] = p_inherited;
	r["editable"] = !p_html_file.is_empty() && p_owner.element_offset >= 0;
	r["element_offset"] = p_owner.element_offset;
	r["owner_node"] = p_inherited ? p_node : -1;
	r["line"] = 0;
	acc.rule = r;
	acc.rank = kind_rank("inline");
	return acc;
}

// The at-rules a rule sits in, outermost first, as the dev tools write them above the selector: `@media (min-width: 640px)`.
Array conditions_of_rule(const String &p_css, const CssStyleSheetData &p_sheet, int p_rule) {
	Array out;
	int current = p_rule;
	for (int guard = 0; guard < 16; guard++) {
		int parent = -1;
		for (int i = 0; i < p_sheet.rules.size() && parent < 0; i++) {
			if (p_sheet.rules[i].at().child_rules.has(current)) {
				parent = i;
			}
		}
		if (parent < 0) {
			break;
		}
		const CssRule &pr = p_sheet.rules[parent];
		const String name = pr.at().at_name;
		if (!name.is_empty() && pr.prelude_span.is_valid() && pr.prelude_span.end <= p_css.length()) {
			const String prelude = p_css.substr(pr.prelude_span.begin, pr.prelude_span.end - pr.prelude_span.begin).strip_edges().replace("\n", " ");
			out.push_front(("@" + name + " " + prelude).strip_edges());
		}
		current = parent;
	}
	return out;
}

Array build_rules(const Array &p_entries, bool p_inherited, int p_node, const InlineOwner &p_owner, const Dictionary &p_context, const StyleTextSource &p_text, bool p_always_inline) {
	const String html_file = p_context.get("html_file", String());
	const String inline_value = p_owner.inline_value;
	HashMap<String, int> by_key;
	Vector<RuleAcc> rules;
	bool has_inline = false;
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary e = p_entries[i];
		String kind = e.get("kind", String("author"));
		if (kind == "author") {
			kind = String(e.get("sheet_path", String())).is_empty() ? "style" : "link";
		}
		has_inline = has_inline || kind == "inline";
		const int sheet_index = e.get("sheet_index", -1);
		const int rule_index = e.get("rule_index", -1);
		const int style_index = e.get("style_index", -1);
		const String selector = e.get("selector", String());
		const String key = vformat("%s%s|%d|%d|%d|%s", p_inherited ? vformat("i%d|", p_node) : String(), kind, sheet_index, style_index, rule_index, kind == "inline" ? String() : selector);
		HashMap<String, int>::Iterator it = by_key.find(key);
		if (!it) {
			RuleAcc acc;
			Dictionary r;
			r["key"] = key;
			r["kind"] = kind;
			r["selector"] = kind == "inline" ? String("element.style") : selector;
			r["file"] = file_of_entry(e, kind, html_file);
			r["style_index"] = style_index;
			r["rule_index"] = rule_index;
			r["sheet_index"] = sheet_index;
			r["inherited"] = p_inherited;
			// A style attribute is edited where its element starts in the file: the selected element's, or the ancestor's of this
			// section (known from the source location it was reported with).
			const bool has_file = !String(r["file"]).is_empty();
			r["editable"] = has_file && kind != "ua" && !(kind == "inline" && p_owner.element_offset < 0);
			if (kind == "inline") {
				r["element_offset"] = p_owner.element_offset;
				r["owner_node"] = p_inherited ? p_node : -1;
			}
			r["line"] = e.get("line", 0);
			r["specificity"] = int64_t(e.get("specificity", 0));
			acc.rule = r;
			acc.rank = kind_rank(kind);
			acc.specificity = e.get("specificity", 0);
			acc.sheet_index = sheet_index;
			acc.rule_index = rule_index;
			by_key[key] = rules.size();
			rules.push_back(acc);
			it = by_key.find(key);
		}
		RuleAcc &acc = rules.write[it->value];
		const bool editable = bool(acc.rule["editable"]);
		if (!bool(e.get("rule_only", false))) { // A rule with no declaration is listed with none.
			acc.decls.push_back(make_decl(e, editable));
		}
		const int line = e.get("line", 0);
		if (line > 0 && (int(acc.rule["line"]) <= 0 || line < int(acc.rule["line"]))) {
			acc.rule["line"] = line;
		}
	}

	// Chrome always shows element.style of the selected element, empty or not, so a declaration can be added to it.
	if (p_always_inline && !has_inline && !html_file.is_empty() && p_owner.element_offset >= 0) {
		rules.push_back(make_inline_rule(html_file, p_owner, p_inherited, p_node));
	}

	// The rule's own line, the switched-off declarations it holds, and the order of its rows.
	for (RuleAcc &acc : rules) {
		const String kind = acc.rule["kind"];
		const String file = acc.rule["file"];
		String location;
		if (kind == "ua") {
			location = "user agent";
		} else if (kind == "inline") {
			location = "style attribute";
			if (!inline_value.is_empty()) {
				Vector<DisabledDeclaration> disabled;
				StylePatch::disabled_in_list(inline_value, disabled);
				for (const DisabledDeclaration &dd : disabled) {
					if (!p_inherited || css_property_name_is_inherited(dd.name)) { // Under "Inherited from", only what inherits.
						acc.decls.push_back(make_disabled_decl(dd, 1 << 20, 0));
					}
				}
			}
		} else {
			const SheetText st = sheet_text_of(kind, file, acc.rule["style_index"], p_text);
			int line = acc.rule["line"];
			if (st.valid) {
				CssStyleSheetData sheet;
				CssSourceScanner::scan(st.css, sheet);
				StyleTarget target;
				target.selector = acc.rule["selector"];
				target.rule_index = acc.rule_index;
				const int rule = StylePatch::locate_rule(st.css, sheet, target);
				if (rule >= 0 && sheet.rules[rule].prelude_span.is_valid()) {
					acc.rule["conditions"] = conditions_of_rule(st.css, sheet, rule);
					int l = 0, c = 0;
					css_offset_to_line_column(st.coords, st.base + sheet.rules[rule].prelude_span.begin, l, c);
					line = l;
					Vector<DisabledDeclaration> disabled;
					CssSourcePatcher::find_disabled_declarations(st.css, sheet, rule, disabled);
					for (const DisabledDeclaration &dd : disabled) {
						if (p_inherited && !css_property_name_is_inherited(dd.name)) {
							continue;
						}
						int dl = 0, dc = 0;
						css_offset_to_line_column(st.coords, st.base + dd.begin, dl, dc);
						acc.decls.push_back(make_disabled_decl(dd, dl, dc));
					}
				}
			}
			acc.rule["line"] = line;
			location = file.get_file() + (line > 0 ? vformat(":%d", line) : String());
			if (kind == "style") {
				location = (file.is_empty() ? String("<style>") : file.get_file()) + (line > 0 ? vformat(":%d", line) : String());
			}
		}
		acc.rule["location"] = location;
		// Source order; the switched-off ones sit where their comment is.
		struct DeclLess {
			bool operator()(const Dictionary &p_a, const Dictionary &p_b) const {
				const int la = p_a["line"], lb = p_b["line"];
				if (la != lb) {
					return la < lb;
				}
				return int(p_a["column"]) < int(p_b["column"]);
			}
		};
		acc.decls.sort_custom<DeclLess>();
		Array decls;
		for (const Dictionary &d : acc.decls) {
			decls.push_back(d);
		}
		acc.rule["decls"] = decls;
	}

	// The strongest rule first.
	struct RuleMore {
		bool operator()(const RuleAcc &p_a, const RuleAcc &p_b) const {
			if (p_a.rank != p_b.rank) {
				return p_a.rank > p_b.rank;
			}
			if (p_a.specificity != p_b.specificity) {
				return p_a.specificity > p_b.specificity;
			}
			if (p_a.sheet_index != p_b.sheet_index) {
				return p_a.sheet_index > p_b.sheet_index;
			}
			return p_a.rule_index > p_b.rule_index;
		}
	};
	rules.sort_custom<RuleMore>();
	Array out;
	for (const RuleAcc &acc : rules) {
		if (p_inherited) {
			// Only what reaches the descendants is listed under "Inherited from": a rule whose declarations, switched off ones
			// included, are all of properties that do not inherit is not.
			bool any = false;
			for (const Variant &d : Array(acc.rule["decls"])) {
				any = any || css_property_name_is_inherited(Dictionary(d).get("property", String()));
			}
			if (!any) {
				continue;
			}
		}
		out.push_back(acc.rule);
	}
	return out;
}

} // namespace

String StyleModel::element_label(const String &p_tag, const String &p_id, const String &p_classes) {
	String label = p_tag;
	if (!p_id.is_empty()) {
		label += "#" + p_id;
	}
	for (const String &c : p_classes.split(" ", false)) {
		label += "." + c;
	}
	return label;
}

Array StyleModel::build_sections(const Array &p_matched, const Array &p_inherited, const Dictionary &p_context, const StyleTextSource &p_text) {
	Array sections;
	Dictionary own;
	own["title"] = String();
	own["inherited"] = false;
	own["node"] = -1;
	InlineOwner self;
	self.element_offset = p_context.get("element_offset", -1);
	self.inline_value = p_context.get("inline_value", String());
	self.known = true;
	own["rules"] = build_rules(p_matched, false, -1, self, p_context, p_text, true);
	sections.push_back(own);
	for (int i = 0; i < p_inherited.size(); i++) {
		const Dictionary src = p_inherited[i];
		// The ancestor's start tag, from where the page says it is: its style attribute is edited there.
		InlineOwner ancestor;
		ancestor.inline_value = src.get("inline_value", String());
		const Dictionary source = src.get("source", Dictionary());
		const String file = source.get("file", String());
		const int line = source.get("line", 0);
		if (!file.is_empty() && line > 0) {
			ancestor.element_offset = StylePatch::offset_of_line_column(p_text.get_text(file), line, source.get("column", 0));
		}
		ancestor.known = true;
		const Array rules = build_rules(src.get("entries", Array()), true, src.get("node", -1), ancestor, p_context, p_text, false);
		if (rules.is_empty()) {
			continue;
		}
		Dictionary s;
		s["title"] = "Inherited from " + element_label(src.get("tag", String()), src.get("id", String()), src.get("classes", String()));
		s["inherited"] = true;
		s["node"] = src.get("node", -1);
		s["rules"] = rules;
		sections.push_back(s);
	}
	return sections;
}

Dictionary StyleModel::pick_new_rule_sheet(const Array &p_matched, const Array &p_sheets, const String &p_html_file) {
	// The sheet of the strongest author rule that matches: the user is already styling the element there.
	int best_sheet = -1;
	int64_t best_spec = -1;
	for (int i = 0; i < p_matched.size(); i++) {
		const Dictionary e = p_matched[i];
		const String kind = e.get("kind", String());
		const int sheet_index = e.get("sheet_index", -1);
		if (kind == "ua" || kind == "inline" || sheet_index < 0) {
			continue;
		}
		const int64_t spec = e.get("specificity", 0);
		if (spec >= best_spec) {
			best_spec = spec;
			best_sheet = sheet_index;
		}
	}
	Dictionary pick;
	int chosen = -1;
	for (int i = 0; i < p_sheets.size() && best_sheet >= 0; i++) {
		if (int(Dictionary(p_sheets[i]).get("sheet_index", -1)) == best_sheet) {
			chosen = i;
		}
	}
	if (chosen < 0) {
		chosen = p_sheets.size() - 1;
	}
	if (chosen >= 0) {
		const Dictionary s = p_sheets[chosen];
		pick["kind"] = s.get("kind", String());
		const String file = s.get("file", String());
		pick["file"] = file.is_empty() ? p_html_file : file;
		pick["style_index"] = s.get("style_index", -1);
		pick["sheet_index"] = s.get("sheet_index", -1);
	}
	return pick;
}

bool StyleModel::make_request(const Dictionary &p_edit, const Dictionary &p_context, StyleSource &r_source, StyleTarget &r_target, StyleOp &r_op, String &r_error) {
	const String kind = p_edit.get("kind", String());
	const Dictionary rule = p_edit.get("rule", Dictionary());
	const Dictionary decl = p_edit.get("decl", Dictionary());
	const String html_file = p_context.get("html_file", String());
	r_target = StyleTarget();
	r_source = StyleSource();
	if (kind == "new_rule") {
		const Dictionary sheet = p_context.get("new_rule_sheet", Dictionary());
		if (sheet.is_empty() || String(sheet.get("file", String())).is_empty()) {
			r_error = "The page has no stylesheet to add the rule to: link a .css file or add a <style> element.";
			return false;
		}
		r_source.file = sheet["file"];
		r_source.kind = String(sheet.get("kind", String())) == "style" ? StyleSource::SOURCE_STYLE_ELEMENT : StyleSource::SOURCE_FILE;
		r_source.style_index = sheet.get("style_index", 0);
		r_op = StyleOp::new_rule(p_edit.get("selector", String()), p_edit.get("name", String()), p_edit.get("value", String()));
		return true;
	}
	if (!bool(rule.get("editable", false))) {
		r_error = String(rule.get("kind", String())) == "ua" ? "The user agent stylesheet cannot be edited." : "This rule has no source file to save to.";
		return false;
	}
	const String rule_kind = rule.get("kind", String());
	r_source.file = rule.get("file", String());
	if (rule_kind == "link") {
		r_source.kind = StyleSource::SOURCE_FILE;
		r_target.where = StyleTarget::WHERE_SHEET;
	} else if (rule_kind == "style") {
		r_source.kind = StyleSource::SOURCE_STYLE_ELEMENT;
		r_source.style_index = rule.get("style_index", 0);
		r_target.where = StyleTarget::WHERE_SHEET;
	} else if (rule_kind == "inline") {
		r_source.kind = StyleSource::SOURCE_ATTRIBUTE;
		// An ancestor's rule carries where its element starts; the selected element's is the context's.
		r_source.element_offset = rule.get("element_offset", p_context.get("element_offset", -1));
		r_target.where = StyleTarget::WHERE_INLINE;
		if (r_source.element_offset < 0) {
			r_error = "Where the element starts in the file is not known.";
			return false;
		}
		if (r_source.file.is_empty()) {
			r_source.file = html_file;
		}
	} else {
		r_error = "This rule cannot be edited.";
		return false;
	}
	r_target.selector = rule.get("selector", String());
	r_target.rule_index = rule.get("rule_index", -1);
	r_target.declaration_index = decl.get("declaration_index", -1);
	r_target.property = decl.get("property", String());
	r_target.value = decl.get("value", String());

	const String name = p_edit.get("name", String());
	const String value = p_edit.get("value", String());
	if (kind == "set_value") {
		r_op = StyleOp::set_value(value);
	} else if (kind == "rename") {
		r_op = StyleOp::rename(name);
	} else if (kind == "add") {
		r_op = StyleOp::add(name, value);
	} else if (kind == "remove") {
		r_op = StyleOp::remove();
	} else if (kind == "disable") {
		r_op = StyleOp::disable();
	} else if (kind == "enable") {
		DisabledDeclaration dd;
		dd.begin = decl.get("disabled_begin", -1);
		dd.end = decl.get("disabled_end", -1);
		dd.name = decl.get("property", String());
		dd.value = decl.get("value", String());
		dd.important = decl.get("important", false);
		r_op = StyleOp::enable(dd);
	} else {
		r_error = vformat("Unknown edit '%s'.", kind);
		return false;
	}
	return true;
}

} // namespace HtmlUI
