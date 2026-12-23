/**************************************************************************/
/*  style_patch.cpp                                                       */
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

#include "style_patch.h"

#include "../style/css_lint.h"
#include "html_source_patcher.h"

#include "core/io/file_access.h"

namespace HtmlUI {

using namespace SourceText;

// ---- Ops ----

StyleOp StyleOp::set_value(const String &p_value) {
	StyleOp op;
	op.kind = SET_VALUE;
	op.value = p_value;
	return op;
}

StyleOp StyleOp::rename(const String &p_name) {
	StyleOp op;
	op.kind = RENAME;
	op.name = p_name;
	return op;
}

StyleOp StyleOp::add(const String &p_name, const String &p_value) {
	StyleOp op;
	op.kind = ADD;
	op.name = p_name;
	op.value = p_value;
	return op;
}

StyleOp StyleOp::remove() {
	StyleOp op;
	op.kind = REMOVE;
	return op;
}

StyleOp StyleOp::disable() {
	StyleOp op;
	op.kind = DISABLE;
	return op;
}

StyleOp StyleOp::enable(const DisabledDeclaration &p_disabled) {
	StyleOp op;
	op.kind = ENABLE;
	op.disabled = p_disabled;
	return op;
}

StyleOp StyleOp::new_rule(const String &p_selector, const String &p_name, const String &p_value) {
	StyleOp op;
	op.kind = NEW_RULE;
	op.selector = p_selector;
	op.name = p_name;
	op.value = p_value;
	return op;
}

String StyleTextSource::get_text(const String &p_file) const {
	return FileAccess::get_file_as_string(p_file);
}

// ---- Small helpers ----

String StylePatch::simplify_selector(const String &p_selector) {
	String out;
	bool space = false;
	for (int i = 0; i < p_selector.length(); i++) {
		if (is_space(p_selector[i])) {
			space = !out.is_empty();
		} else {
			if (space) {
				out += " ";
				space = false;
			}
			out += String::chr(p_selector[i]);
		}
	}
	return out;
}

void StylePatch::split_important(const String &p_text, String &r_value, bool &r_important) {
	String value = p_text.strip_edges();
	r_important = false;
	const int imp = value.to_lower().rfind("!important");
	if (imp >= 0 && value.substr(imp + 10).strip_edges().is_empty()) {
		r_important = true;
		value = value.substr(0, imp).strip_edges();
	}
	r_value = value;
}

String StylePatch::selector_for_element(const String &p_tag, const String &p_id, const Vector<String> &p_classes) {
	if (!p_id.is_empty()) {
		return "#" + p_id;
	}
	String out;
	for (const String &c : p_classes) {
		if (!c.is_empty()) {
			out += "." + c;
		}
	}
	return out.is_empty() ? p_tag : out;
}

int StylePatch::offset_of_line_column(const String &p_text, int p_line, int p_column) {
	if (p_line < 1 || p_column < 1) {
		return -1;
	}
	const int length = p_text.length();
	int line = 1;
	int line_start = 0;
	for (int i = 0; i < length && line < p_line; i++) {
		const char32_t c = p_text[i];
		if (c == '\n' || c == '\f' || (c == '\r' && (i + 1 >= length || p_text[i + 1] != '\n'))) {
			line++;
			line_start = i + 1;
		}
	}
	if (line != p_line) {
		return -1;
	}
	const int offset = line_start + p_column - 1;
	return offset <= length ? offset : -1;
}

void StylePatch::changed_lines(const StylePatchResult &p_result, int &r_from, int &r_to) {
	r_from = 1;
	r_to = 1;
	if (p_result.edits.is_empty()) {
		return;
	}
	int begin = p_result.edits[0].begin;
	int length = p_result.edits[0].replacement.length();
	for (const SourceEdit &e : p_result.edits) {
		if (e.begin < begin) {
			begin = e.begin;
			length = e.replacement.length();
		}
	}
	int col = 0;
	css_offset_to_line_column(p_result.new_text, begin, r_from, col);
	css_offset_to_line_column(p_result.new_text, begin + length, r_to, col);
}

int StylePatch::element_at_offset(const HtmlSourceTree &p_tree, int p_offset) {
	for (int i = 1; i < p_tree.nodes.size(); i++) {
		const HtmlSourceNode &n = p_tree.nodes[i];
		if (n.type == HtmlSourceNode::ELEMENT && n.start_tag_span.is_valid() && n.start_tag_span.begin == p_offset) {
			return i;
		}
	}
	return -1;
}

// ---- Finding the declaration in the text ----

int StylePatch::locate_rule(const String &p_css, const CssStyleSheetData &p_sheet, const StyleTarget &p_target) {
	const String want = simplify_selector(p_target.selector);
	if (p_target.rule_index >= 0 && p_target.rule_index < p_sheet.rules.size() && simplify_selector(CssSourceScanner::get_prelude_text(p_css, p_sheet.rules[p_target.rule_index])) == want) {
		return p_target.rule_index;
	}
	for (int i = 0; i < p_sheet.rules.size(); i++) {
		if (simplify_selector(CssSourceScanner::get_prelude_text(p_css, p_sheet.rules[i])) == want) {
			return i;
		}
	}
	return -1;
}

static bool _decl_matches(const CssDeclaration &p_decl, const String &p_property) {
	const String n = String(p_decl.name);
	return n == p_property || (!p_property.begins_with("--") && n == p_property.to_lower());
}

bool StylePatch::locate_declaration(const String &p_css, const CssStyleSheetData &p_sheet, const StyleTarget &p_target, int &r_rule, int &r_declaration) {
	r_rule = -1;
	r_declaration = -1;
	const String want = simplify_selector(p_target.selector);
	// The page's own index first, then every rule with the same selector.
	Vector<int> candidates;
	if (p_target.rule_index >= 0 && p_target.rule_index < p_sheet.rules.size()) {
		candidates.push_back(p_target.rule_index);
	}
	for (int i = 0; i < p_sheet.rules.size(); i++) {
		if (i != p_target.rule_index) {
			candidates.push_back(i);
		}
	}
	for (int rule : candidates) {
		if (simplify_selector(CssSourceScanner::get_prelude_text(p_css, p_sheet.rules[rule])) != want) {
			continue;
		}
		const Vector<CssDeclaration> &decls = p_sheet.rules[rule].declarations;
		if (p_target.declaration_index >= 0 && p_target.declaration_index < decls.size() && _decl_matches(decls[p_target.declaration_index], p_target.property)) {
			r_rule = rule;
			r_declaration = p_target.declaration_index;
			return true;
		}
		for (int i = decls.size() - 1; i >= 0; i--) {
			if (_decl_matches(decls[i], p_target.property)) {
				r_rule = rule;
				r_declaration = i;
				return true;
			}
		}
	}
	return false;
}

void StylePatch::disabled_in_sheet(const String &p_css, const StyleTarget &p_target, Vector<DisabledDeclaration> &r_out) {
	CssStyleSheetData sheet;
	CssSourceScanner::scan(p_css, sheet);
	const int rule = locate_rule(p_css, sheet, p_target);
	if (rule >= 0) {
		CssSourcePatcher::find_disabled_declarations(p_css, sheet, rule, r_out);
	}
}

void StylePatch::disabled_in_list(const String &p_list, Vector<DisabledDeclaration> &r_out) {
	CssSourcePatcher::find_disabled_declarations_in_list(p_list, r_out);
}

static String _declaration_gone(const StyleTarget &p_target) {
	return vformat("The file no longer has \"%s\" in %s: it changed since the page was loaded.", p_target.property, p_target.where == StyleTarget::WHERE_INLINE ? "the style attribute" : p_target.selector);
}

// ---- The edits ----

bool StylePatch::css_edits(const String &p_css, const StyleTarget &p_target, const StyleOp &p_op, Vector<SourceEdit> &r_edits, String &r_error) {
	r_edits.clear();
	r_error = String();
	if (p_op.kind == StyleOp::NEW_RULE) {
		const String selector = p_op.selector.strip_edges();
		if (selector.is_empty()) {
			r_error = "A rule needs a selector.";
			return false;
		}
		Vector<String> names, values;
		if (!p_op.name.strip_edges().is_empty()) {
			names.push_back(p_op.name.strip_edges().to_lower());
			values.push_back(p_op.value.strip_edges());
		}
		r_edits = CssSourcePatcher::add_rule(p_css, selector, names, values);
		return true;
	}
	CssStyleSheetData sheet;
	CssSourceScanner::scan(p_css, sheet);
	if (p_op.kind == StyleOp::ENABLE) {
		if (p_op.disabled.end > p_css.length() || p_css.substr(p_op.disabled.begin, 2) != "/*") {
			r_error = "The commented-out declaration is not where it was: the file changed.";
			return false;
		}
		r_edits = CssSourcePatcher::enable_declaration(p_css, p_op.disabled);
		return true;
	}
	if (p_op.kind == StyleOp::ADD) {
		const int rule = locate_rule(p_css, sheet, p_target);
		if (rule < 0) {
			r_error = vformat("Rule \"%s\" was not found in the stylesheet.", p_target.selector);
			return false;
		}
		String value;
		bool important = false;
		split_important(p_op.value, value, important);
		if (p_op.name.strip_edges().is_empty() || value.is_empty()) {
			r_error = "A declaration needs a name and a value.";
			return false;
		}
		r_edits = CssSourcePatcher::add_declaration(p_css, sheet, rule, p_op.name.strip_edges(), value, important, &r_error);
		return r_error.is_empty();
	}
	int rule = 0, decl = 0;
	if (!locate_declaration(p_css, sheet, p_target, rule, decl)) {
		r_error = _declaration_gone(p_target);
		return false;
	}
	switch (p_op.kind) {
		case StyleOp::SET_VALUE: {
			String value;
			bool important = false;
			split_important(p_op.value, value, important);
			if (value.is_empty()) {
				r_edits = CssSourcePatcher::remove_declaration(p_css, sheet, rule, decl, &r_error);
			} else {
				r_edits = CssSourcePatcher::set_declaration_at(p_css, sheet, rule, decl, value, important ? 1 : 0, &r_error);
			}
		} break;
		case StyleOp::RENAME: {
			if (p_op.name.strip_edges().is_empty()) {
				r_edits = CssSourcePatcher::remove_declaration(p_css, sheet, rule, decl, &r_error);
			} else {
				r_edits = CssSourcePatcher::rename_declaration(p_css, sheet, rule, decl, p_op.name, &r_error);
			}
		} break;
		case StyleOp::REMOVE: {
			r_edits = CssSourcePatcher::remove_declaration(p_css, sheet, rule, decl, &r_error);
		} break;
		case StyleOp::DISABLE: {
			r_edits = CssSourcePatcher::disable_declaration(p_css, sheet, rule, decl, &r_error);
		} break;
		default: {
			r_error = "Unknown edit.";
		} break;
	}
	return r_error.is_empty();
}

bool StylePatch::list_edits(const String &p_list, const StyleTarget &p_target, const StyleOp &p_op, Vector<SourceEdit> &r_edits, String &r_error) {
	r_edits.clear();
	r_error = String();
	if (p_op.kind == StyleOp::ENABLE) {
		if (p_op.disabled.end > p_list.length() || p_list.substr(p_op.disabled.begin, 2) != "/*") {
			r_error = "The commented-out declaration is not where it was: the style attribute changed.";
			return false;
		}
		r_edits = CssSourcePatcher::enable_declaration(p_list, p_op.disabled);
		return true;
	}
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_list, decls);
	if (p_op.kind == StyleOp::ADD) {
		String value;
		bool important = false;
		split_important(p_op.value, value, important);
		if (p_op.name.strip_edges().is_empty() || value.is_empty()) {
			r_error = "A declaration needs a name and a value.";
			return false;
		}
		// set_declaration_in_list would change an existing declaration of the name: an added one goes after the others.
		const String added = p_op.name.strip_edges().to_lower() + ": " + value + (important ? " !important" : "") + ";";
		const String body = p_list.strip_edges(false, true);
		const int end = body.length();
		if (decls.is_empty()) {
			r_edits.push_back(SourceEdit(0, p_list.length(), added));
		} else if (body.ends_with(";")) {
			r_edits.push_back(SourceEdit(end, end, " " + added));
		} else {
			r_edits.push_back(SourceEdit(end, end, "; " + added));
		}
		return true;
	}
	int decl = -1;
	if (p_target.declaration_index >= 0 && p_target.declaration_index < decls.size() && _decl_matches(decls[p_target.declaration_index], p_target.property)) {
		decl = p_target.declaration_index;
	}
	for (int i = decls.size() - 1; i >= 0 && decl < 0; i--) {
		if (_decl_matches(decls[i], p_target.property)) {
			decl = i;
		}
	}
	if (decl < 0) {
		r_error = _declaration_gone(p_target);
		return false;
	}
	switch (p_op.kind) {
		case StyleOp::SET_VALUE: {
			String value;
			bool important = false;
			split_important(p_op.value, value, important);
			if (value.is_empty()) {
				r_edits = CssSourcePatcher::remove_declaration_at_in_list(p_list, decl, &r_error);
			} else {
				r_edits = CssSourcePatcher::set_declaration_at_in_list(p_list, decl, value, important ? 1 : 0, &r_error);
			}
		} break;
		case StyleOp::RENAME: {
			if (p_op.name.strip_edges().is_empty()) {
				r_edits = CssSourcePatcher::remove_declaration_at_in_list(p_list, decl, &r_error);
			} else {
				r_edits = CssSourcePatcher::rename_declaration_in_list(p_list, decl, p_op.name, &r_error);
			}
		} break;
		case StyleOp::REMOVE: {
			r_edits = CssSourcePatcher::remove_declaration_at_in_list(p_list, decl, &r_error);
		} break;
		case StyleOp::DISABLE: {
			r_edits = CssSourcePatcher::disable_declaration_in_list(p_list, decl, &r_error);
		} break;
		default: {
			r_error = "Unknown edit.";
		} break;
	}
	return r_error.is_empty();
}

// ---- Whole file ----

StylePatchResult StylePatch::compute(const StyleSource &p_source, const StyleTarget &p_target, const StyleOp &p_op, const StyleTextSource &p_text) {
	StylePatchResult r;
	r.file = p_source.file;
	if (p_source.file.is_empty()) {
		r.error = "This declaration has no source file.";
		return r;
	}
	r.old_text = p_text.get_text(p_source.file);
	if (r.old_text.is_empty() && !FileAccess::exists(p_source.file) && p_source.kind == StyleSource::SOURCE_FILE && p_op.kind != StyleOp::NEW_RULE) {
		r.error = vformat("Could not read %s.", p_source.file);
		return r;
	}
	switch (p_source.kind) {
		case StyleSource::SOURCE_FILE: {
			if (!css_edits(r.old_text, p_target, p_op, r.edits, r.error)) {
				return r;
			}
			r.new_text = SourceText::apply_edits(r.old_text, r.edits);
			r.old_sheet_text = r.old_text;
			r.sheet_text = r.new_text;
		} break;
		case StyleSource::SOURCE_STYLE_ELEMENT: {
			const HtmlSourceTree tree = HtmlSourceTree::scan(r.old_text);
			Vector<int> elements;
			tree.get_elements(elements);
			int style = -1, n = 0;
			for (int e : elements) {
				if (tree.get(e).tag == "style" && n++ == p_source.style_index) {
					style = e;
				}
			}
			if (style < 0 || tree.get(style).children.is_empty()) {
				r.error = vformat("The <style> element was not found in %s.", p_source.file);
				return r;
			}
			const SourceSpan text_span = tree.get(tree.get(style).children[0]).span;
			const String css = r.old_text.substr(text_span.begin, text_span.end - text_span.begin);
			Vector<SourceEdit> css_patch;
			if (!css_edits(css, p_target, p_op, css_patch, r.error)) {
				return r;
			}
			if (p_op.kind == StyleOp::NEW_RULE) {
				// The new rule is as indented as the last one of the <style> element.
				CssStyleSheetData sheet;
				CssSourceScanner::scan(css, sheet);
				if (!sheet.top_level.is_empty()) {
					const String indent = line_indent(css, sheet.rules[sheet.top_level[sheet.top_level.size() - 1]].span.begin);
					if (!indent.is_empty()) {
						for (SourceEdit &e : css_patch) {
							Vector<String> lines = e.replacement.split("\n", true);
							for (int i = 0; i < lines.size(); i++) {
								if (!lines[i].is_empty() && lines[i] != "\r") {
									lines.write[i] = indent + lines[i];
								}
							}
							e.replacement = String("\n").join(lines);
						}
					}
				}
			}
			r.edits = offset_edits(css_patch, text_span.begin);
			r.new_text = SourceText::apply_edits(r.old_text, r.edits);
			r.old_sheet_text = css;
			r.sheet_text = SourceText::apply_edits(css, css_patch);
		} break;
		case StyleSource::SOURCE_ATTRIBUTE: {
			const HtmlSourceTree tree = HtmlSourceTree::scan(r.old_text);
			const int node = element_at_offset(tree, p_source.element_offset);
			if (node < 0) {
				r.error = "The element is not where it was in the file: the file changed.";
				return r;
			}
			const HtmlSourceNode::Attr *attr = tree.get(node).find_attribute("style");
			const String old_list = attr ? attr->value : String();
			r.old_attribute_value = old_list;
			r.had_attribute = attr != nullptr;
			Vector<SourceEdit> list_patch;
			if (!list_edits(old_list, p_target, p_op, list_patch, r.error)) {
				return r;
			}
			const String new_list = SourceText::apply_edits(old_list, list_patch);
			r.attribute_value = new_list;
			if (new_list == old_list) {
				break;
			}
			if (new_list.strip_edges().is_empty()) {
				r.attribute_removed = true;
				r.edits = HtmlSourcePatcher::remove_attribute(r.old_text, tree, node, "style", &r.error);
			} else {
				r.edits = HtmlSourcePatcher::set_attribute(r.old_text, tree, node, "style", new_list, &r.error);
			}
			if (!r.error.is_empty()) {
				return r;
			}
			r.new_text = SourceText::apply_edits(r.old_text, r.edits);
		} break;
	}
	if (r.edits.is_empty() && r.new_text.is_empty()) {
		r.new_text = r.old_text;
	}
	r.changed = r.new_text != r.old_text;
	return r;
}

} // namespace HtmlUI
