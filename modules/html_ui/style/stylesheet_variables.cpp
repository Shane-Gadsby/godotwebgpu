/**************************************************************************/
/*  stylesheet_variables.cpp                                              */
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

#include "stylesheet_variables.h"

#include "../dom/html_dom.h"
#include "../dom/html_parser.h"
#include "computed_style.h"
#include "css_values.h"

namespace HtmlUI {

namespace {

// Where the lines of a text start, for offset to line and column.
struct LineTable {
	Vector<int> starts;
	LineTable(const String &p_text) {
		starts.push_back(0);
		for (int i = 0; i < p_text.length(); i++) {
			if (p_text[i] == '\n') {
				starts.push_back(i + 1);
			}
		}
	}
	// 1-based line and column of an offset.
	void locate(int p_offset, int &r_line, int &r_column) const {
		int lo = 0;
		int hi = starts.size() - 1;
		while (lo < hi) {
			const int mid = (lo + hi + 1) / 2;
			if (starts[mid] <= p_offset) {
				lo = mid;
			} else {
				hi = mid - 1;
			}
		}
		r_line = lo + 1;
		r_column = p_offset - starts[lo] + 1;
	}
};

bool is_root_selector(const String &p_selector) {
	const Vector<String> parts = p_selector.split(",");
	for (const String &part : parts) {
		const String s = part.strip_edges().to_lower();
		if (s == ":root" || s == "html" || s == "*" || s == "body") {
			return true;
		}
	}
	return false;
}

// One style sheet's custom properties; p_base is the offset of the sheet's text in the file.
void scan_sheet(const CssStyleSheetData &sheet, int p_base, const LineTable &p_lines, const String &p_path, int &r_rule_counter, Vector<StylesheetVariable> &r_out) {
	const String &p_css = sheet.source;
	for (int ri = 0; ri < sheet.rules.size(); ri++) {
		const CssRule &rule = sheet.rules[ri];
		const int rule_id = r_rule_counter + ri;
		if (rule.type == CSS_RULE_PROPERTY) {
			// `@property --name { initial-value: ... }`: the variable's default, listed with the rule's own selector.
			for (const CssDeclaration &decl : rule.declarations) {
				if (decl.name != SNAME("initial-value") || !String(rule.at().name).begins_with("--") || rule.at().name.length() <= 2) {
					continue;
				}
				StylesheetVariable v;
				v.name = rule.at().name;
				v.file = p_path;
				v.offset = p_base + MAX(0, decl.span.begin);
				v.end_offset = p_base + MAX(0, decl.span.end);
				p_lines.locate(v.offset, v.line, v.column);
				v.selector = "@property " + rule.at().name;
				v.rule = rule_id;
				v.initial_value = true;
				v.tokens = decl.value;
				while (!v.tokens.is_empty() && (v.tokens[v.tokens.size() - 1].type == CSS_TOKEN_EOF || v.tokens[v.tokens.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
					v.tokens.resize(v.tokens.size() - 1);
				}
				v.value_text = css_serialize_tokens(v.tokens).strip_edges();
				r_out.push_back(v);
			}
			continue;
		}
		if (rule.type != CSS_RULE_STYLE) {
			continue;
		}
		String selector;
		if (rule.prelude_span.is_valid() && rule.prelude_span.end <= p_css.length()) {
			selector = p_css.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges();
		}
		for (const CssDeclaration &decl : rule.declarations) {
			const String name = decl.name;
			if (!name.begins_with("--") || name.length() <= 2) {
				continue;
			}
			StylesheetVariable v;
			v.name = name;
			v.file = p_path;
			v.offset = p_base + MAX(0, decl.span.begin);
			v.end_offset = p_base + MAX(0, decl.span.end);
			p_lines.locate(v.offset, v.line, v.column);
			v.selector = selector;
			v.root_scope = is_root_selector(selector);
			v.rule = rule_id;
			v.tokens = decl.value;
			while (!v.tokens.is_empty() && (v.tokens[v.tokens.size() - 1].type == CSS_TOKEN_EOF || v.tokens[v.tokens.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
				v.tokens.resize(v.tokens.size() - 1);
			}
			v.value_text = css_serialize_tokens(v.tokens).strip_edges();
			r_out.push_back(v);
		}
	}
	r_rule_counter += sheet.rules.size();
}

// The first family of a font-family declaration (an @font-face holds one), and the first url() of a src list.
String first_family(const CssTokenList &p_tokens) {
	String out;
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_COMMA) {
			break;
		}
		if (t.type == CSS_TOKEN_STRING || t.type == CSS_TOKEN_IDENT) {
			out += (out.is_empty() ? "" : " ") + t.value;
		}
	}
	return out;
}

String first_url(const CssTokenList &p_tokens) {
	for (int i = 0; i < p_tokens.size(); i++) {
		const CssToken &t = p_tokens[i];
		if (t.type == CSS_TOKEN_URL) {
			return t.value;
		}
		if (t.type == CSS_TOKEN_FUNCTION && t.value == "url") {
			for (int j = i + 1; j < p_tokens.size() && p_tokens[j].type != CSS_TOKEN_CLOSE_PAREN; j++) {
				if (p_tokens[j].type == CSS_TOKEN_STRING) {
					return p_tokens[j].value;
				}
			}
		}
	}
	return String();
}

void scan_faces(const CssStyleSheetData &sheet, int p_base, const LineTable &p_lines, const String &p_path, Vector<StylesheetFontFace> &r_out) {
	for (const CssRule &rule : sheet.rules) {
		if (rule.type != CSS_RULE_FONT_FACE) {
			continue;
		}
		StylesheetFontFace face;
		face.file = p_path;
		for (const CssDeclaration &d : rule.declarations) {
			if (d.name == "font-family") {
				face.family = first_family(d.value);
			} else if (d.name == "src") {
				const String url = first_url(d.value);
				face.url = url.is_empty() ? url : css_resolve_url(url, p_path);
			} else if (d.name == "font-weight") {
				for (const CssToken &t : d.value) {
					if (t.type == CSS_TOKEN_NUMBER) {
						face.weight = (int)t.number;
						break;
					}
					if (t.type == CSS_TOKEN_IDENT && (t.value == "bold" || t.value == "bolder")) {
						face.weight = 700;
						break;
					}
				}
			} else if (d.name == "font-style") {
				for (const CssToken &t : d.value) {
					if (t.type == CSS_TOKEN_IDENT && (t.value == "italic" || t.value == "oblique")) {
						face.italic = true;
					}
				}
			}
		}
		if (face.family.is_empty()) {
			continue;
		}
		p_lines.locate(p_base + MAX(0, rule.span.begin), face.line, face.column);
		r_out.push_back(face);
	}
}

bool parse_color_with(const CssTokenList &p_tokens, const Color &p_current, Color &r_color) {
	if (p_tokens.is_empty()) {
		return false;
	}
	ComputedStyle style;
	style.color = p_current;
	StyleContext ctx;
	ctx.style = &style;
	TokenReader reader(p_tokens);
	return css_parse_color(reader, ctx, r_color) && reader.at_end();
}

} // namespace

bool StylesheetVariables::is_html_path(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	return ext == "html" || ext == "htm";
}

bool StylesheetVariables::is_stylesheet_path(const String &p_path) {
	return p_path.get_extension().to_lower() == "css" || is_html_path(p_path);
}

StylesheetFileScan StylesheetVariables::scan_text(const String &p_text, const String &p_path) {
	StylesheetFileScan scan;
	scan.path = p_path;
	const LineTable lines(p_text);
	int rule_counter = 0;
	if (!is_html_path(p_path)) {
		CssStyleSheetData sheet;
		css_parse_stylesheet(p_text, sheet);
		scan_sheet(sheet, 0, lines, p_path, rule_counter, scan.variables);
		scan_faces(sheet, 0, lines, p_path, scan.font_faces);
		return scan;
	}
	Dom dom;
	if (html_parse_document(p_text, dom) != OK) {
		return scan;
	}
	for (uint32_t i = 0; i < dom.size(); i++) {
		if (!dom.is_alive(i)) {
			continue;
		}
		const Node &n = dom.get(i);
		if (n.type != NODE_ELEMENT || n.tag != SNAME("style")) {
			continue;
		}
		// A <style> holds one text node: raw text, so its source is what the CSS parser reads.
		for (NodeId c = n.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			const Node &t = dom.get(c);
			const SourceSpan text_span = dom.get_span(c);
			if (t.type == NODE_TEXT && text_span.is_valid()) {
				CssStyleSheetData sheet;
				css_parse_stylesheet(t.text, sheet);
				scan_sheet(sheet, text_span.begin, lines, p_path, rule_counter, scan.variables);
				scan_faces(sheet, text_span.begin, lines, p_path, scan.font_faces);
			}
		}
	}
	return scan;
}

StylesheetFileScan StylesheetVariables::scan_parsed(const String &p_file_text, const String &p_path, const Vector<ParsedSheet> &p_sheets) {
	StylesheetFileScan scan;
	scan.path = p_path;
	const LineTable lines(p_file_text);
	int rule_counter = 0;
	for (const ParsedSheet &parsed : p_sheets) {
		if (parsed.sheet) {
			scan_sheet(*parsed.sheet, parsed.base, lines, p_path, rule_counter, scan.variables);
			scan_faces(*parsed.sheet, parsed.base, lines, p_path, scan.font_faces);
		}
	}
	return scan;
}

bool StylesheetVariables::parse_color(const CssTokenList &p_tokens, Color &r_color) {
	// Once with a black currentcolor and once with a white one: a colour that differs depends on it, and is not a fixed colour.
	Color black_result;
	Color white_result;
	if (!parse_color_with(p_tokens, Color(0, 0, 0, 1), black_result) || !parse_color_with(p_tokens, Color(1, 1, 1, 1), white_result)) {
		return false;
	}
	if (!black_result.is_equal_approx(white_result)) {
		return false;
	}
	r_color = black_result;
	return true;
}

bool StylesheetVariables::parse_color_text(const String &p_text, Color &r_color) {
	CssTokenList tokens;
	css_tokenize(p_text, tokens);
	while (!tokens.is_empty() && tokens[tokens.size() - 1].type == CSS_TOKEN_EOF) {
		tokens.resize(tokens.size() - 1);
	}
	return parse_color(tokens, r_color);
}

String StylesheetVariables::color_to_css(const Color &p_color) {
	const String hex = "#" + p_color.to_html(p_color.a < 1.0f);
	return hex;
}

// ---- Index ----

void StylesheetVariables::scan_font_faces(const CssStyleSheetData &p_sheet, const String &p_path, Vector<StylesheetFontFace> &r_faces) {
	const LineTable lines(p_sheet.source);
	scan_faces(p_sheet, 0, lines, p_path, r_faces);
}

int StylesheetVariableIndex::_find_file(const String &p_path) const {
	for (int i = 0; i < files.size(); i++) {
		if (files[i].path == p_path) {
			return i;
		}
	}
	return -1;
}

void StylesheetVariableIndex::clear() {
	by_name.clear();
	by_name_valid = false;
	resolved_valid = false;
	pending_names.clear();
	files.clear();
	resolved_tokens.clear();
	resolved_ok.clear();
}

namespace {

bool tokens_equal(const CssTokenList &p_a, const CssTokenList &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		const CssToken &a = p_a[i];
		const CssToken &b = p_b[i];
		// Not the spans: where a token is written does not change what it means.
		if (a.type != b.type || a.number_is_integer != b.number_is_integer || a.hash_is_id != b.hash_is_id || a.number != b.number || a.value != b.value) {
			return false;
		}
	}
	return true;
}

// Whether two declarations resolve the same way: the same name, the same rule of the file (a var() prefers the declarations of its own
// rule), the same scope, the same value.
bool same_declaration(const StylesheetVariable &p_a, const StylesheetVariable &p_b) {
	return p_a.rule == p_b.rule && p_a.root_scope == p_b.root_scope && p_a.initial_value == p_b.initial_value && p_a.name == p_b.name && tokens_equal(p_a.tokens, p_b.tokens);
}

} // namespace

void StylesheetVariableIndex::_rewrite_by_name(const String &p_name, int p_file, const Vector<int> &p_new_indices) {
	Vector<VarRef> &list = by_name.get_or_add(p_name);
	Vector<VarRef> out;
	int i = 0;
	for (; i < list.size() && list[i].file < p_file; i++) {
		out.push_back(list[i]);
	}
	for (const int vi : p_new_indices) {
		VarRef r;
		r.file = p_file;
		r.variable = vi;
		out.push_back(r);
	}
	for (; i < list.size(); i++) {
		if (list[i].file > p_file) {
			out.push_back(list[i]);
		}
	}
	if (out.is_empty()) {
		by_name.erase(p_name);
	} else {
		list = out;
	}
}

bool StylesheetVariableIndex::_replace_file(int p_index, const StylesheetFileScan &p_scan) {
	const StylesheetFileScan old = files[p_index];
	StylesheetFileScan next = p_scan;
	const Vector<StylesheetVariable> &old_vars = old.variables;
	Vector<StylesheetVariable> &new_vars = next.variables;

	// The usual edit changes no declaration: the same variables in the same places with the same values (only where they are written
	// moved). Nothing is resolved again, and the new scan takes over what the old one resolved.
	bool same = old_vars.size() == new_vars.size();
	for (int i = 0; same && i < old_vars.size(); i++) {
		same = same_declaration(old_vars[i], new_vars[i]);
	}
	if (same) {
		for (int i = 0; i < new_vars.size(); i++) {
			StylesheetVariable &v = new_vars.write[i];
			v.is_color = old_vars[i].is_color;
			v.color = old_vars[i].color;
			v.problem = old_vars[i].problem;
		}
		files.write[p_index] = next;
		return true;
	}

	// Declarations by name, old and new: a name is unchanged when the same declarations come in the same order.
	HashMap<String, Vector<int>> old_by_name;
	HashMap<String, Vector<int>> new_by_name;
	for (int i = 0; i < old_vars.size(); i++) {
		old_by_name[old_vars[i].name].push_back(i);
	}
	for (int i = 0; i < new_vars.size(); i++) {
		new_by_name[new_vars[i].name].push_back(i);
	}
	Vector<CssTokenList> next_tokens;
	next_tokens.resize(new_vars.size());
	Vector<uint8_t> next_ok;
	next_ok.resize(new_vars.size());
	next_ok.fill(0);
	const Vector<CssTokenList> &old_tokens = resolved_tokens[p_index];
	const Vector<uint8_t> &old_ok = resolved_ok[p_index];

	for (const KeyValue<String, Vector<int>> &kv : new_by_name) {
		const Vector<int> *old_list = old_by_name.getptr(kv.key);
		bool unchanged = old_list && old_list->size() == kv.value.size();
		for (int k = 0; unchanged && k < kv.value.size(); k++) {
			unchanged = same_declaration(old_vars[(*old_list)[k]], new_vars[kv.value[k]]);
		}
		if (unchanged) {
			bool moved = false;
			for (int k = 0; k < kv.value.size(); k++) {
				const int from = (*old_list)[k];
				const int to = kv.value[k];
				StylesheetVariable &v = new_vars.write[to];
				v.is_color = old_vars[from].is_color;
				v.color = old_vars[from].color;
				v.problem = old_vars[from].problem;
				next_tokens.write[to] = old_tokens[from];
				next_ok.write[to] = old_ok[from];
				moved = moved || from != to;
			}
			if (moved) {
				_rewrite_by_name(kv.key, p_index, kv.value);
			}
		} else {
			pending_names.insert(kv.key);
			_rewrite_by_name(kv.key, p_index, kv.value);
		}
	}
	for (const KeyValue<String, Vector<int>> &kv : old_by_name) {
		if (!new_by_name.has(kv.key)) {
			// A name the file no longer declares.
			pending_names.insert(kv.key);
			_rewrite_by_name(kv.key, p_index, Vector<int>());
		}
	}
	files.write[p_index] = next;
	resolved_tokens.write[p_index] = next_tokens;
	resolved_ok.write[p_index] = next_ok;
	return true;
}

void StylesheetVariableIndex::set_file(const StylesheetFileScan &p_scan) {
	const int existing = _find_file(p_scan.path);
	if (existing >= 0 && by_name_valid && resolved_valid) {
		_replace_file(existing, p_scan);
		return;
	}
	by_name_valid = false;
	resolved_valid = false;
	if (existing >= 0) {
		files.write[existing] = p_scan;
		return;
	}
	int at = files.size();
	for (int i = 0; i < files.size(); i++) {
		if (p_scan.path < files[i].path) {
			at = i;
			break;
		}
	}
	files.insert(at, p_scan);
}

void StylesheetVariableIndex::remove_file(const String &p_path) {
	by_name_valid = false;
	resolved_valid = false;
	const int existing = _find_file(p_path);
	if (existing >= 0) {
		files.remove_at(existing);
	}
}

Vector<String> StylesheetVariableIndex::get_paths() const {
	Vector<String> paths;
	for (const StylesheetFileScan &f : files) {
		paths.push_back(f.path);
	}
	return paths;
}

int StylesheetVariableIndex::get_variable_count() const {
	int n = 0;
	for (const StylesheetFileScan &f : files) {
		n += f.variables.size();
	}
	return n;
}

StylesheetVariableIndex::VarRef StylesheetVariableIndex::_lookup(const String &p_name, int p_from_file, int p_from_rule) const {
	// Priorities, a later declaration beating an earlier one within one: same rule, root rule of the same file, root rule of any
	// file, any rule of the same file, any rule.
	VarRef best[5];
	// An @property's initial-value is the last resort: the same file's, then any.
	VarRef initial[2];
	auto consider = [&](int fi, int vi) {
		const StylesheetVariable &v = files[fi].variables[vi];
		const bool same_file = fi == p_from_file;
		VarRef r;
		r.file = fi;
		r.variable = vi;
		if (v.initial_value) {
			initial[same_file ? 0 : 1] = r;
			return;
		}
		if (same_file && v.rule == p_from_rule) {
			best[0] = r;
		}
		if (same_file && v.root_scope) {
			best[1] = r;
		}
		if (v.root_scope) {
			best[2] = r;
		}
		if (same_file) {
			best[3] = r;
		}
		best[4] = r;
	};
	if (by_name_valid) {
		const Vector<VarRef> *declarations = by_name.getptr(p_name);
		if (declarations) {
			for (const VarRef &r : *declarations) {
				consider(r.file, r.variable);
			}
		}
	} else {
		for (int fi = 0; fi < files.size(); fi++) {
			const Vector<StylesheetVariable> &vars = files[fi].variables;
			for (int vi = 0; vi < vars.size(); vi++) {
				if (vars[vi].name == p_name) {
					consider(fi, vi);
				}
			}
		}
	}
	for (int i = 0; i < 5; i++) {
		if (best[i].file >= 0) {
			return best[i];
		}
	}
	for (int i = 0; i < 2; i++) {
		if (initial[i].file >= 0) {
			return initial[i];
		}
	}
	return VarRef();
}

// Substitutes var() in a file's declarations one at a time, remembering the results; a reference to a declaration that is being
// resolved is a cycle, and every declaration on the way round is invalid.
class IndexResolver : public VarLookup {
public:
	StylesheetVariableIndex &index;
	Vector<Vector<uint8_t>> state; // 0 not yet, 1 in progress, 2 done
	struct Frame {
		int file;
		int variable;
		bool in_cycle = false;
	};
	Vector<Frame> stack;
	int cur_file = 0;
	int cur_rule = 0;
	bool failed_by_cycle = false;

	// p_all: every declaration is made again. Otherwise the tables describe the files already, every declaration is taken as resolved,
	// and the caller marks the ones to make again with invalidate().
	IndexResolver(StylesheetVariableIndex &p_index, bool p_all = true) :
			index(p_index) {
		state.resize(index.files.size());
		if (!p_all) {
			for (int i = 0; i < index.files.size(); i++) {
				state.write[i].resize(index.files[i].variables.size());
				state.write[i].fill(2);
			}
			return;
		}
		index.resolved_tokens.resize(index.files.size());
		index.resolved_ok.resize(index.files.size());
		for (int i = 0; i < index.files.size(); i++) {
			const int n = index.files[i].variables.size();
			state.write[i].resize(n);
			state.write[i].fill(0);
			index.resolved_tokens.write[i].resize(n);
			index.resolved_ok.write[i].resize(n);
			index.resolved_ok.write[i].fill(0);
			for (int v = 0; v < n; v++) {
				index.resolved_tokens.write[i].write[v].clear();
			}
		}
	}

	void invalidate(int p_file, int p_variable) {
		state.write[p_file].write[p_variable] = 0;
		index.resolved_ok.write[p_file].write[p_variable] = 0;
		index.resolved_tokens.write[p_file].write[p_variable].clear();
	}

	// False when the declaration is invalid.
	bool resolve(int p_file, int p_variable) {
		if (state[p_file][p_variable] == 2) {
			return index.resolved_ok[p_file][p_variable] != 0;
		}
		if (state[p_file][p_variable] == 1) {
			// A cycle: everything from that declaration up is part of it.
			for (int i = stack.size() - 1; i >= 0; i--) {
				stack.write[i].in_cycle = true;
				if (stack[i].file == p_file && stack[i].variable == p_variable) {
					break;
				}
			}
			return false;
		}
		state.write[p_file].write[p_variable] = 1;
		Frame frame;
		frame.file = p_file;
		frame.variable = p_variable;
		stack.push_back(frame);

		StylesheetVariable &var = index.files.write[p_file].variables.write[p_variable];
		CssTokenList out;
		bool ok = true;
		if (css_has_var(var.tokens)) {
			const int saved_file = cur_file;
			const int saved_rule = cur_rule;
			cur_file = p_file;
			cur_rule = var.rule;
			ok = css_substitute_var(var.tokens.ptr(), var.tokens.size(), *this, out);
			cur_file = saved_file;
			cur_rule = saved_rule;
		} else {
			out = var.tokens;
		}

		const bool in_cycle = stack[stack.size() - 1].in_cycle;
		stack.resize(stack.size() - 1);
		state.write[p_file].write[p_variable] = 2;

		var.is_color = false;
		var.problem = String();
		if (in_cycle) {
			ok = false;
			var.problem = "cycle";
		} else if (!ok) {
			var.problem = "unresolved var()";
		}
		if (ok) {
			index.resolved_tokens.write[p_file].write[p_variable] = out;
			index.resolved_ok.write[p_file].write[p_variable] = 1;
			Color c;
			if (StylesheetVariables::parse_color(out, c)) {
				var.is_color = true;
				var.color = c;
			} else {
				var.problem = "not a colour";
			}
		}
		return ok;
	}

	virtual const CssTokenList *lookup(const StringName &p_name) override {
		const StylesheetVariableIndex::VarRef r = index._lookup(String(p_name), cur_file, cur_rule);
		if (r.file < 0) {
			return nullptr;
		}
		// resolve() changes cur_file and cur_rule for its own substitution and puts them back.
		if (!resolve(r.file, r.variable)) {
			return nullptr;
		}
		return &index.resolved_tokens[r.file][r.variable];
	}
};

void StylesheetVariableIndex::resolve() {
	if (by_name_valid && resolved_valid) {
		if (pending_names.is_empty()) {
			return;
		}
		// Files were replaced in place. What needs resolving again: the declarations of the names that changed, and every declaration
		// that reads one of those names or the name of another such declaration, to any depth (a var() reads declarations of the
		// names it names, so nothing else can change). A name a declaration of another file shares is read by the same references.
		HashMap<String, Vector<VarRef>> readers; // Name read -> the declarations that name it.
		for (int fi = 0; fi < files.size(); fi++) {
			const Vector<StylesheetVariable> &vars = files[fi].variables;
			for (int vi = 0; vi < vars.size(); vi++) {
				VarRef r;
				r.file = fi;
				r.variable = vi;
				for (const CssToken &t : vars[vi].tokens) {
					// Any custom property name in the value, a fallback's included, which is a superset of what var() reads.
					if (t.type == CSS_TOKEN_IDENT && t.value.length() > 2 && t.value.begins_with("--")) {
						Vector<VarRef> &list = readers[t.value];
						if (list.is_empty() || list[list.size() - 1].file != fi || list[list.size() - 1].variable != vi) {
							list.push_back(r);
						}
					}
				}
			}
		}
		Vector<Vector<uint8_t>> dirty;
		dirty.resize(files.size());
		for (int fi = 0; fi < files.size(); fi++) {
			dirty.write[fi].resize(files[fi].variables.size());
			dirty.write[fi].fill(0);
		}
		Vector<VarRef> to_resolve;
		Vector<String> queue;
		HashSet<String> queued;
		auto mark = [&](const VarRef &r) {
			if (dirty[r.file][r.variable]) {
				return;
			}
			dirty.write[r.file].write[r.variable] = 1;
			to_resolve.push_back(r);
			const String &name = files[r.file].variables[r.variable].name;
			if (!queued.has(name)) {
				queued.insert(name);
				queue.push_back(name);
			}
		};
		for (const String &name : pending_names) {
			const Vector<VarRef> *declarations = by_name.getptr(name);
			if (declarations) {
				for (const VarRef &r : *declarations) {
					mark(r);
				}
			}
			if (!queued.has(name)) {
				queued.insert(name);
				queue.push_back(name);
			}
		}
		for (int q = 0; q < queue.size(); q++) {
			const Vector<VarRef> *list = readers.getptr(queue[q]);
			if (list) {
				for (const VarRef &r : *list) {
					mark(r);
				}
			}
		}
		pending_names.clear();
		IndexResolver resolver(*this, false);
		for (const VarRef &r : to_resolve) {
			resolver.invalidate(r.file, r.variable);
		}
		for (const VarRef &r : to_resolve) {
			resolver.resolve(r.file, r.variable);
		}
		return;
	}
	by_name.clear();
	for (int fi = 0; fi < files.size(); fi++) {
		for (int vi = 0; vi < files[fi].variables.size(); vi++) {
			VarRef r;
			r.file = fi;
			r.variable = vi;
			by_name.get_or_add(files[fi].variables[vi].name).push_back(r);
		}
	}
	by_name_valid = true;
	pending_names.clear();
	IndexResolver resolver(*this);
	for (int fi = 0; fi < files.size(); fi++) {
		for (int vi = 0; vi < files[fi].variables.size(); vi++) {
			resolver.resolve(fi, vi);
		}
	}
	resolved_valid = true;
}

Vector<StylesheetVariable> StylesheetVariableIndex::get_color_variables() const {
	Vector<StylesheetVariable> out;
	for (const StylesheetFileScan &f : files) {
		for (const StylesheetVariable &v : f.variables) {
			if (v.is_color) {
				out.push_back(v);
			}
		}
	}
	return out;
}

Vector<StylesheetFontFace> StylesheetVariableIndex::get_font_faces() const {
	Vector<StylesheetFontFace> out;
	for (const StylesheetFileScan &file : files) {
		out.append_array(file.font_faces);
	}
	return out;
}

bool StylesheetVariableIndex::substitute(const CssTokenList &p_tokens, const String &p_from_file, CssTokenList &r_tokens, int p_from_rule) const {
	if (!css_has_var(p_tokens)) {
		r_tokens = p_tokens;
		return true;
	}
	struct Lookup : VarLookup {
		const StylesheetVariableIndex &index;
		int from_file;
		int from_rule;
		Lookup(const StylesheetVariableIndex &p_index, int p_from_file, int p_from_rule) :
				index(p_index), from_file(p_from_file), from_rule(p_from_rule) {}
		virtual const CssTokenList *lookup(const StringName &p_name) override {
			const VarRef r = index._lookup(String(p_name), from_file, from_rule);
			if (r.file < 0 || r.file >= index.resolved_ok.size() || r.variable >= index.resolved_ok[r.file].size() || !index.resolved_ok[r.file][r.variable]) {
				return nullptr;
			}
			return &index.resolved_tokens[r.file][r.variable];
		}
	} lookup(*this, _find_file(p_from_file), p_from_rule);
	CssTokenList out;
	if (!css_substitute_var(p_tokens.ptr(), p_tokens.size(), lookup, out)) {
		return false;
	}
	r_tokens = out;
	return true;
}

const StylesheetVariable *StylesheetVariableIndex::find_variable(const String &p_name, const String &p_from_file) const {
	const VarRef r = _lookup(p_name, _find_file(p_from_file), -1);
	if (r.file < 0) {
		return nullptr;
	}
	return &files[r.file].variables[r.variable];
}

bool StylesheetVariableIndex::resolve_tokens(const String &p_name, const String &p_from_file, CssTokenList &r_tokens) const {
	const VarRef r = _lookup(p_name, _find_file(p_from_file), -1);
	if (r.file < 0 || r.file >= resolved_ok.size() || r.variable >= resolved_ok[r.file].size() || !resolved_ok[r.file][r.variable]) {
		return false;
	}
	r_tokens = resolved_tokens[r.file][r.variable];
	return true;
}

bool StylesheetVariableIndex::resolve_color(const String &p_name, const String &p_from_file, Color &r_color) const {
	const StylesheetVariable *v = find_variable(p_name, p_from_file);
	if (!v || !v->is_color) {
		return false;
	}
	r_color = v->color;
	return true;
}

} // namespace HtmlUI
