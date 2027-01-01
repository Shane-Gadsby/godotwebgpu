/**************************************************************************/
/*  lang_quick_fixes.cpp                                                  */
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

#include "../style/style_engine.h"
#include "lang_catalog.h"
#include "lang_navigation.h"
#include "lang_problems.h"
#include "lang_text.h"

#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

String slice(const String &p_text, const LangRange &p_range) {
	return p_range.is_valid() && p_range.end <= p_text.length() ? p_text.substr(p_range.begin, p_range.length()) : String();
}

// The range plus the white space before it back to the start of its line, and the one line break after it, when that leaves the
// rest of the lines as they were (the thing had its lines to itself); otherwise the range with the blanks that followed it.
LangRange whole_lines(const String &p_text, const LangRange &p_range) {
	int b = p_range.begin;
	while (b > 0 && (p_text[b - 1] == ' ' || p_text[b - 1] == '\t')) {
		b--;
	}
	int e = p_range.end;
	while (e < p_text.length() && (p_text[e] == ' ' || p_text[e] == '\t')) {
		e++;
	}
	const bool line_start = b == 0 || p_text[b - 1] == '\n' || p_text[b - 1] == '\r';
	const bool line_end = e >= p_text.length() || p_text[e] == '\n' || p_text[e] == '\r';
	if (line_start && line_end) {
		if (e < p_text.length() && p_text[e] == '\r') {
			e++;
		}
		if (e < p_text.length() && p_text[e] == '\n') {
			e++;
		}
		return LangRange(b, e);
	}
	return LangRange(p_range.begin, e);
}

// The range with the white space before it (an attribute is taken out with the space that separated it).
LangRange with_leading_space(const String &p_text, const LangRange &p_range) {
	int b = p_range.begin;
	while (b > 0 && (p_text[b - 1] == ' ' || p_text[b - 1] == '\t')) {
		b--;
	}
	return LangRange(b, p_range.end);
}

String line_indent(const String &p_text, int p_offset) {
	int start = p_offset;
	while (start > 0 && p_text[start - 1] != '\n' && p_text[start - 1] != '\r') {
		start--;
	}
	int end = start;
	while (end < p_text.length() && (p_text[end] == ' ' || p_text[end] == '\t')) {
		end++;
	}
	return p_text.substr(start, end - start);
}

struct Fixer {
	const LangDocument &doc;
	const ProjectIndexSnapshot *snap;
	const LangDiagnostic &problem;
	const String &indent;
	const String &text;
	Vector<LangQuickFix> out;

	Fixer(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangDiagnostic &p_problem, const String &p_indent) :
			doc(p_doc), snap(p_snapshot), problem(p_problem), indent(p_indent), text(p_doc.get_text()) {}

	void add(const String &p_title, const Vector<SourceEdit> &p_edits, int p_caret = -1) {
		LangQuickFix f;
		f.title = p_title;
		f.edits = p_edits;
		f.caret = p_caret;
		out.push_back(f);
	}
	void add_one(const String &p_title, const SourceEdit &p_edit, int p_caret = -1) {
		Vector<SourceEdit> e;
		e.push_back(p_edit);
		add(p_title, e, p_caret);
	}

	void change_to(const String &p_prefix, const Vector<String> &p_names, const String &p_shown_prefix = String()) {
		for (const String &n : p_names) {
			add_one(vformat("Change to '%s%s'", p_shown_prefix, n), SourceEdit(problem.range.begin, problem.range.end, p_prefix + n));
		}
	}
	void remove(const String &p_title, const LangRange &p_range) {
		if (!p_range.is_valid()) {
			return;
		}
		const LangRange r = whole_lines(text, p_range);
		add_one(p_title, SourceEdit(r.begin, r.end, String()));
	}

	Vector<String> declared_names(LangSymbolKind p_kind) const;
	// An @import the parser dropped for coming after another rule: taken out where it is and put back where Chrome reads it, after the
	// sheet's leading @charset and @import rules (or at its start).
	void move_import_to_top();
	// Fixes that write to another file (task 316): a method in the page's script, a rule in a style sheet the page links.
	void create_handler();
	void add_rule_in_linked_sheets(const String &p_name);
	void add_text_in_linked_sheets(const String &p_title, const String &p_body, const String &p_variable = String());
	// A new rule at the end of the file's style sheet (or in a new <style> element); the "|" in p_rule is where the caret goes.
	bool add_rule(const String &p_title, const String &p_rule);
	bool add_variable(const String &p_name);
	void unknown_property();
	void property_fixes();
	void suppress();
	void run();
};

Vector<String> Fixer::declared_names(LangSymbolKind p_kind) const {
	Vector<String> names;
	HashSet<String> seen;
	for (const LangSymbol &s : doc.get_symbols()) {
		if (s.role == ROLE_DECLARATION && s.kind == p_kind && !seen.has(s.name)) {
			seen.insert(s.name);
			names.push_back(s.name);
		}
	}
	if (snap) {
		for (const LangNameInfo &n : snap->get_names(p_kind)) {
			if (n.declarations > 0 && !seen.has(n.name)) {
				seen.insert(n.name);
				names.push_back(n.name);
			}
		}
	}
	return names;
}

bool Fixer::add_rule(const String &p_title, const String &p_rule) {
	SourceEdit edit;
	String body = p_rule;
	const int caret_mark = body.find("|");
	body = body.replace("|", "");
	String replacement;
	int base = 0;
	if (doc.get_file_kind() == FILE_CSS) {
		edit.begin = edit.end = text.length();
		replacement = String(text.is_empty() || text.ends_with("\n") ? "" : "\n") + (text.is_empty() ? "" : "\n");
		base = replacement.length();
		replacement += body + "\n";
	} else if (doc.get_file_kind() == FILE_HTML) {
		const LangRegion *region = nullptr;
		for (const LangSheet &sheet : doc.get_sheets()) {
			if (!sheet.declarations_only && sheet.region >= 0) {
				const LangRegion &r = doc.get_regions()[sheet.region];
				if (r.kind == REGION_CSS_SHEET && r.node >= 0) {
					region = &r;
				}
			}
		}
		if (region) {
			int line_start = region->range.end;
			while (line_start > region->range.begin && text[line_start - 1] != '\n') {
				line_start--;
			}
			bool blank = true;
			for (int i = line_start; i < region->range.end; i++) {
				blank = blank && (text[i] == ' ' || text[i] == '\t');
			}
			if (blank && line_start > region->range.begin) {
				edit.begin = edit.end = line_start;
				replacement = body + "\n";
			} else {
				edit.begin = edit.end = region->range.end;
				replacement = "\n" + body + "\n";
				base = 1;
			}
		} else {
			int at = 0;
			String lead;
			for (const HtmlSourceNode &n : doc.get_tree().nodes) {
				if (n.type == HtmlSourceNode::ELEMENT && n.tag == "head" && n.start_tag_span.is_valid() && !n.start_tag_unterminated) {
					at = n.start_tag_span.end;
					lead = "\n";
					break;
				}
			}
			edit.begin = edit.end = at;
			replacement = lead + "<style>\n" + body + "\n</style>" + (at == 0 ? "\n" : "");
			base = lead.length() + 8;
		}
	} else {
		return false;
	}
	edit.replacement = replacement;
	add_one(p_title, edit, caret_mark >= 0 ? edit.begin + base + caret_mark : -1);
	return true;
}

// The edit that declares a custom property in the :root (or html) rule of p_doc, when it has one outside a declarations-only sheet.
// r_caret is where the caret goes after it, in the text after the edit.
static bool root_declaration_edit(const LangDocument &p_doc, const String &p_name, const String &p_indent, SourceEdit &r_edit, int &r_caret) {
	const String &text = p_doc.get_text();
	for (const LangSheet &sheet : p_doc.get_sheets()) {
		if (sheet.declarations_only) {
			continue;
		}
		for (const CssRule &rule : sheet.data.rules) {
			if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid() || !rule.block_span.is_valid() || rule.block_span.end <= rule.block_span.begin) {
				continue;
			}
			const String selector = sheet.data.source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges();
			if (selector != ":root" && selector != "html") {
				continue;
			}
			const int close = rule.block_span.end - 1 + sheet.base;
			if (close < 0 || close >= text.length() || text[close] != '}') {
				continue;
			}
			int line_start = close;
			while (line_start > 0 && text[line_start - 1] != '\n') {
				line_start--;
			}
			bool own_line = true;
			for (int i = line_start; i < close; i++) {
				own_line = own_line && (text[i] == ' ' || text[i] == '\t');
			}
			const String declaration = p_name + ": |;";
			if (own_line) {
				const String lead = line_indent(text, rule.prelude_span.begin + sheet.base) + p_indent;
				r_edit.begin = r_edit.end = line_start;
				r_edit.replacement = lead + declaration.replace("|", "") + "\n";
				r_caret = line_start + lead.length() + p_name.length() + 2;
			} else {
				r_edit.begin = r_edit.end = close;
				r_edit.replacement = " " + declaration.replace("|", "") + " ";
				r_caret = close + 1 + p_name.length() + 2;
			}
			return true;
		}
	}
	return false;
}

bool Fixer::add_variable(const String &p_name) {
	const String title = vformat("Declare '%s' in :root", p_name);
	SourceEdit e;
	int caret = -1;
	if (root_declaration_edit(doc, p_name, indent, e, caret)) {
		add_one(title, e, caret);
		return true;
	}
	return add_rule(title, vformat(":root {\n%s%s: |;\n}", indent, p_name));
}

void Fixer::suppress() {
	if (problem.severity == SEVERITY_ERROR || problem.code.is_empty()) {
		return;
	}
	int at = 0;
	for (const LangToken &t : doc.get_tokens()) {
		if (t.kind == TOKEN_HTML_DIRECTIVE) {
			at = t.end;
			while (at < text.length() && text[at] != '\n') {
				at++;
			}
			at = MIN(at + 1, text.length());
		}
		break;
	}
	const bool css = doc.get_file_kind() == FILE_CSS;
	String comment = css ? "/* html-ui-ignore: " + problem.code + " */\n" : "<!-- html-ui-ignore: " + problem.code + " -->\n";
	if (at > 0 && at == text.length() && !text.ends_with("\n")) {
		comment = "\n" + comment;
	}
	LangQuickFix f;
	f.title = vformat("Ignore '%s' in this file", problem.code);
	f.edits.push_back(SourceEdit(at, at, comment));
	f.is_suppress = true;
	out.push_back(f);
}

void Fixer::property_fixes() {
	remove("Remove the declaration", problem.scope);
}

void Fixer::unknown_property() {
	const String name = problem.property.to_lower();
	String unprefixed = name;
	for (const char *prefix : { "-webkit-", "-moz-", "-ms-", "-o-", "-khtml-" }) {
		if (name.begins_with(prefix)) {
			unprefixed = name.substr(String(prefix).length());
		}
	}
	if (unprefixed != name && css_is_supported_property(StringName(unprefixed))) {
		add_one(vformat("Use '%s'", unprefixed), SourceEdit(problem.range.begin, problem.range.end, unprefixed));
	}
	if (!name.begins_with("-") && css_is_supported_property(StringName("-godot-" + name))) {
		add_one("Add the -godot- prefix", SourceEdit(problem.range.begin, problem.range.begin, "-godot-"));
	}
	Vector<String> all;
	for (const StringName &n : css_get_supported_properties()) {
		all.push_back(String(n));
	}
	change_to(String(), lang_nearest_names(name, all, 3));
	property_fixes();
}

void Fixer::move_import_to_top() {
	for (const LangSheet &sheet : doc.get_sheets()) {
		if (sheet.declarations_only || sheet.region < 0) {
			continue;
		}
		const LangRange region = doc.get_regions()[sheet.region].range;
		if (!region.contains_range(problem.range)) {
			continue;
		}
		const CssDroppedRule *dropped = nullptr;
		for (const CssDroppedRule &d : sheet.data.dropped_rules) {
			if (d.at_rule && d.at_name == StringName("import") && d.span.begin + sheet.base == problem.range.begin) {
				dropped = &d;
				break;
			}
		}
		if (!dropped) {
			return;
		}
		// Where the leading @charset and @import rules end (a rule is leading while everything before it is).
		int insert_at = 0; // local to the sheet
		bool any_rule = false;
		for (int top : sheet.data.top_level) {
			const CssRule &r = sheet.data.rules[top];
			const bool leading = r.type == CSS_RULE_IMPORT || (r.type == CSS_RULE_UNKNOWN_AT && r.at().at_name == StringName("charset"));
			if (!leading) {
				if (!any_rule) {
					insert_at = r.span.begin;
				}
				break;
			}
			any_rule = true;
			insert_at = r.span.end;
		}
		if (any_rule && insert_at > dropped->span.begin) {
			return; // already ahead of the place (it was dropped for another reason)
		}
		int stmt_begin = dropped->span.begin + sheet.base;
		int stmt_end = dropped->span.end + sheet.base;
		const String statement = text.substr(stmt_begin, stmt_end - stmt_begin).strip_edges();
		Vector<SourceEdit> edits;
		const LangRange gone = whole_lines(text, LangRange(stmt_begin, stmt_end));
		edits.push_back(SourceEdit(gone.begin, gone.end, String()));
		int at = insert_at + sheet.base;
		String lead, tail = "\n";
		if (any_rule) {
			lead = "\n"; // on the line after the last leading rule
			// (the rule ends at its ';', so the line break after it stays where it is)
		} else {
			// Before the first rule: on its own line, with the first rule's indentation.
			const String indent_here = line_indent(text, at);
			tail = "\n" + indent_here;
		}
		edits.push_back(SourceEdit(at, at, lead + (any_rule ? line_indent(text, MAX(0, at - 1)) : String()) + statement + (any_rule ? String() : tail)));
		add("Move @import to the top of the sheet", edits);
		return;
	}
}

void Fixer::create_handler() {
	if (!snap || doc.get_file_kind() != FILE_HTML) {
		return;
	}
	const String script = snap->get_own_script(doc.get_path());
	const Ref<LangDocument> script_doc = script.is_empty() ? Ref<LangDocument>() : snap->get_document(script);
	if (script_doc.is_null()) {
		return;
	}
	const String name = slice(text, problem.range);
	if (name.is_empty()) {
		return;
	}
	// `on:click="pick(item, 2)"` passes two arguments; `on:click="pick"` gets the event.
	String params = "event: HtmlEvent";
	int at = problem.range.end;
	if (at < text.length() && text[at] == '(') {
		int depth = 0;
		int commas = 0;
		bool any = false;
		for (int i = at; i < text.length(); i++) {
			const char32_t c = text[i];
			if (c == '(' || c == '[' || c == '{') {
				depth++;
			} else if (c == ')' || c == ']' || c == '}') {
				depth--;
				if (depth == 0) {
					break;
				}
			} else if (c == ',' && depth == 1) {
				commas++;
			} else if (depth >= 1 && !lang_is_space(c)) {
				any = true;
			}
		}
		params = String();
		for (int i = 0; any && i <= commas; i++) {
			params += (i > 0 ? ", " : "") + vformat("arg%d", i + 1);
		}
	}
	const bool braced = script.get_extension().to_lower() == "gdb";
	const String body = braced ? vformat("func %s(%s) {\n\tpass\n}\n", name, params) : vformat("func %s(%s):\n\tpass\n", name, params);
	const String &st = script_doc->get_text();
	const String lead = st.is_empty() || st.ends_with("\n\n") ? String() : (st.ends_with("\n") ? String("\n") : String("\n\n"));
	LangQuickFix f;
	f.title = vformat("Create method '%s' in %s", name, script.get_file());
	LangFileEdit e;
	e.file = script;
	e.edit = SourceEdit(st.length(), st.length(), lead + body);
	f.file_edits.push_back(e);
	out.push_back(f);
}

// A fix per style sheet the page links (or the sheet imports), each writing p_body at the end of that sheet. p_title is a format with
// the sheet's file name in it.
void Fixer::add_text_in_linked_sheets(const String &p_title, const String &p_body, const String &p_variable) {
	if (!snap) {
		return;
	}
	HashSet<String> seen;
	for (const LangSymbol &s : doc.get_symbols()) {
		if (s.kind != SYMBOL_PATH || s.role != ROLE_USAGE) {
			continue;
		}
		const String sheet = lang_resolve_path(doc.get_path(), s.name);
		const Ref<LangDocument> sheet_doc = sheet.is_empty() ? Ref<LangDocument>() : snap->get_document(sheet);
		if (sheet_doc.is_null() || sheet_doc->get_file_kind() != FILE_CSS || seen.has(sheet)) {
			continue;
		}
		seen.insert(sheet);
		const String &st = sheet_doc->get_text();
		LangQuickFix f;
		f.title = vformat(p_title, sheet.get_file());
		LangFileEdit e;
		e.file = sheet;
		int caret = -1;
		if (p_variable.is_empty() || !root_declaration_edit(**sheet_doc, p_variable, indent, e.edit, caret)) {
			const String lead = st.is_empty() ? String() : (st.ends_with("\n") ? String("\n") : String("\n\n"));
			e.edit = SourceEdit(st.length(), st.length(), lead + p_body + "\n");
		}
		f.file_edits.push_back(e);
		out.push_back(f);
	}
}

void Fixer::add_rule_in_linked_sheets(const String &p_name) {
	add_text_in_linked_sheets(vformat("Create the rule '.%s' in %%s", p_name), vformat(".%s {\n%s\n}", p_name, indent));
}

void Fixer::run() {
	const String &code = problem.code;
	const String name = slice(text, problem.range);
	if (code == "css.unknown-property") {
		unknown_property();
	} else if (code == "css.unsupported-property" || code == "css.invalid-value") {
		property_fixes();
	} else if (code == "css.duplicate-property") {
		remove(problem.severity == SEVERITY_WARNING ? "Remove the repeated declaration" : "Remove the overridden declaration", problem.scope);
	} else if (code == "css.unknown-variable") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_CUSTOM_PROPERTY), 3));
		add_variable(name);
		add_text_in_linked_sheets(vformat("Declare '%s' in :root of %%s", name), vformat(":root {\n%s%s: ;\n}", indent, name), name);
	} else if (code == "css.unknown-keyframes") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_KEYFRAMES), 3));
		add_rule(vformat("Create @keyframes '%s'", name), vformat("@keyframes %s {\n%sfrom { | }\n%sto { }\n}", name, indent, indent));
		add_text_in_linked_sheets(vformat("Create @keyframes '%s' in %%s", name), vformat("@keyframes %s {\n%sfrom { }\n%sto { }\n}", name, indent, indent));
	} else if (code == "css.unused-rule") {
		remove("Remove the unused rule", problem.scope);
	} else if (code == "html.unknown-class") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_CLASS), 3), ".");
		add_rule(vformat("Create the rule '.%s'", name), vformat(".%s {\n%s|\n}", name, indent));
		add_rule_in_linked_sheets(name);
	} else if (code == "html.unknown-id") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_ID), 3), "#");
	} else if (code == "html.unknown-handler") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_HANDLER), 3));
		create_handler();
	} else if (code == "html.unknown-slot") {
		change_to(String(), lang_nearest_names(name, declared_names(SYMBOL_SLOT), 3));
	} else if (code == "html.unknown-component") {
		Vector<String> tags;
		if (snap) {
			for (const LangComponentInfo &c : snap->get_components()) {
				tags.push_back(c.tag);
			}
		}
		change_to(String(), lang_nearest_names(name, tags, 3), "<");
	} else if (code == "html.unknown-binding") {
		const int colon = name.find_char(':');
		const int dot = name.find_char('.');
		if (colon >= 0) {
			const int kind_end = dot < 0 ? name.length() : dot;
			const String kind = name.substr(colon + 1, kind_end - colon - 1);
			Vector<String> kinds;
			for (const LangBindingKind &k : LangCatalog::get_binding_kinds()) {
				kinds.push_back(k.name);
			}
			for (const String &k : lang_nearest_names(kind, kinds, 3)) {
				add_one(vformat("Change to 'bind:%s'", k), SourceEdit(problem.range.begin + colon + 1, problem.range.begin + kind_end, k));
			}
		}
	} else if (code == "html.duplicate-attribute") {
		if (problem.scope.is_valid()) {
			const LangRange r = with_leading_space(text, problem.scope);
			add_one("Remove the repeated attribute", SourceEdit(r.begin, r.end, String()));
		}
	} else if (code == "html.empty-handler" || code == "html.empty-binding") {
		if (problem.scope.is_valid()) {
			const LangRange r = with_leading_space(text, problem.scope);
			add_one(code == "html.empty-handler" ? "Remove the empty handler" : "Remove the empty binding", SourceEdit(r.begin, r.end, String()));
		}
	} else if (code == "html.unexpected-end-tag") {
		remove("Remove the end tag", problem.range);
	} else if (code == "html.unclosed-tag") {
		for (const HtmlSourceNode &n : doc.get_tree().nodes) {
			if (n.type != HtmlSourceNode::ELEMENT || n.name_span.begin != problem.range.begin || !n.start_tag_span.is_valid()) {
				continue;
			}
			int at = n.start_tag_span.end;
			String lead;
			if (!n.children.is_empty()) {
				const HtmlSourceNode &last = doc.get_tree().get(n.children[n.children.size() - 1]);
				if (last.span.is_valid()) {
					at = last.span.end;
					// Where its content ends: the white space after the last child belongs to what follows.
					while (at > n.start_tag_span.end && lang_is_space(text[at - 1])) {
						at--;
					}
					// A multi-line element is closed on its own line, level with its start tag.
					if (doc.get_lines().position_at(n.start_tag_span.begin).line != doc.get_lines().position_at(at).line) {
						lead = "\n" + line_indent(text, n.start_tag_span.begin);
					}
				}
			}
			const String closer = "</" + n.tag + ">";
			add_one(vformat("Add '%s'", closer), SourceEdit(at, at, lead + closer), at + lead.length() + closer.length());
			break;
		}
	} else if (code == "css.syntax" && problem.message.begins_with("@import must come before")) {
		move_import_to_top();
	} else if (code == "css.unclosed-comment") {
		add_one("Close the comment", SourceEdit(text.length(), text.length(), text.ends_with("\n") ? "*/\n" : "\n*/"));
	} else if (code == "html.unterminated-comment") {
		add_one("Close the comment", SourceEdit(text.length(), text.length(), text.ends_with("\n") ? "-->\n" : "\n-->"));
	}
	suppress();
}

} // namespace

Vector<LangQuickFix> lang_quick_fixes(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangDiagnostic &p_problem, const String &p_indent_unit) {
	Fixer f(p_doc, p_snapshot, p_problem, p_indent_unit);
	f.run();
	return f.out;
}

} // namespace HtmlUI
