/**************************************************************************/
/*  keyframes_source.cpp                                                  */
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

#include "keyframes_source.h"

#include "../css/css_types.h"
#include "../style/css_lint.h"

namespace HtmlUI {

namespace {

Vector<SourceEdit> failed(String *r_error, const String &p_message) {
	if (r_error) {
		*r_error = p_message;
	}
	return Vector<SourceEdit>();
}

bool valid_span(const String &p_css, const SourceSpan &p_span) {
	return p_span.is_valid() && p_span.end >= p_span.begin && p_span.end <= p_css.length();
}

// Where the offsets in a selector list "0%, 50%, to" are: [begin, end) of each.
void split_offsets(const String &p_css, int p_begin, int p_end, Vector<SourceSpan> &r_spans) {
	int start = p_begin;
	for (int i = p_begin; i <= p_end; i++) {
		if (i == p_end || p_css[i] == ',') {
			SourceSpan s;
			s.begin = start;
			s.end = i;
			int b = s.begin, e = s.end;
			SourceText::trim_range(p_css, b, e);
			s.begin = b;
			s.end = e;
			r_spans.push_back(s);
			start = i + 1;
		}
	}
}

} // namespace

String KeyframesSource::format_percent(float p_fraction) {
	const double pct = Math::round(p_fraction * 10000.0) / 100.0;
	String s = String::num(pct, 2);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s + "%";
}

void KeyframesSource::scan(const String &p_css, Vector<KeyframesRule> &r_rules) {
	r_rules.clear();
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_css, sheet);
	for (const CssRule &rule : sheet.rules) {
		if (rule.type != CSS_RULE_KEYFRAMES) {
			continue;
		}
		KeyframesRule kr;
		kr.name = rule.at().name;
		kr.span = rule.span;
		int line = 1, column = 1;
		css_offset_to_line_column(p_css, rule.span.begin, line, column);
		kr.line = line;
		for (const CssKeyframe &frame : rule.at().keyframes) {
			KeyframeBlock block;
			block.span = frame.span;
			block.offsets = frame.offsets;
			if (!valid_span(p_css, frame.span)) {
				continue;
			}
			const int brace = p_css.find_char('{', frame.span.begin);
			if (brace < 0 || brace > frame.span.end) {
				continue;
			}
			split_offsets(p_css, frame.span.begin, brace, block.offset_spans);
			if (block.offset_spans.size() != block.offsets.size()) {
				block.offset_spans.clear(); // The selector is not what the parser read: offsets cannot be edited one by one.
			}
			for (const CssDeclaration &d : frame.declarations) {
				StyleProperty p;
				p.name = d.name;
				if (d.value_span.is_valid() && d.value_span.end <= p_css.length()) {
					p.value = p_css.substr(d.value_span.begin, d.value_span.end - d.value_span.begin).strip_edges();
				}
				block.declarations.push_back(p);
			}
			kr.blocks.push_back(block);
		}
		r_rules.push_back(kr);
	}
}

Vector<SourceEdit> KeyframesSource::set_offset(const String &p_css, const KeyframesRule &p_rule, int p_block, int p_offset_index, float p_fraction, String *r_error) {
	if (p_block < 0 || p_block >= p_rule.blocks.size()) {
		return failed(r_error, "No such keyframe.");
	}
	const KeyframeBlock &block = p_rule.blocks[p_block];
	if (p_offset_index < 0 || p_offset_index >= block.offset_spans.size() || !valid_span(p_css, block.offset_spans[p_offset_index])) {
		return failed(r_error, "This keyframe's selector cannot be edited in place.");
	}
	Vector<SourceEdit> edits;
	const SourceSpan &s = block.offset_spans[p_offset_index];
	const String text = format_percent(CLAMP(p_fraction, 0.0f, 1.0f));
	if (p_css.substr(s.begin, s.end - s.begin) != text) {
		edits.push_back(SourceEdit(s.begin, s.end, text));
	}
	return edits;
}

Vector<SourceEdit> KeyframesSource::set_declaration(const String &p_css, const KeyframesRule &p_rule, int p_block, const String &p_name, const String &p_value, String *r_error) {
	if (p_block < 0 || p_block >= p_rule.blocks.size() || !valid_span(p_css, p_rule.blocks[p_block].span)) {
		return failed(r_error, "No such keyframe.");
	}
	// The block on its own is a style rule; the patchers for style rules edit it, and the edits move to where the block is.
	const SourceSpan &span = p_rule.blocks[p_block].span;
	const String text = p_css.substr(span.begin, span.end - span.begin);
	CssStyleSheetData sheet;
	CssSourceScanner::scan(text, sheet);
	if (sheet.rules.is_empty()) {
		return failed(r_error, "The keyframe could not be read.");
	}
	String error;
	Vector<SourceEdit> edits;
	if (p_value.strip_edges().is_empty()) {
		for (int i = sheet.rules[0].declarations.size() - 1; i >= 0; i--) {
			if (String(sheet.rules[0].declarations[i].name) == p_name) {
				edits = CssSourcePatcher::remove_declaration(text, sheet, 0, i, &error);
				break;
			}
		}
	} else {
		edits = CssSourcePatcher::set_declaration(text, sheet, 0, p_name, p_value, -1, &error);
	}
	if (!error.is_empty()) {
		return failed(r_error, error);
	}
	return SourceText::offset_edits(edits, span.begin);
}

Vector<SourceEdit> KeyframesSource::add_block(const String &p_css, const KeyframesRule &p_rule, float p_fraction, const Vector<StyleProperty> &p_declarations, String *r_error) {
	if (p_rule.blocks.is_empty()) {
		return failed(r_error, "The animation has no keyframe to put the new one beside.");
	}
	const String eol = SourceText::detect_eol(p_css);
	const String unit = SourceText::detect_indent_unit(p_css);
	bool multi_line = false;
	for (const KeyframeBlock &b : p_rule.blocks) {
		if (valid_span(p_css, b.span) && p_css.substr(b.span.begin, b.span.end - b.span.begin).contains("\n")) {
			multi_line = true;
		}
	}
	const KeyframeBlock &first = p_rule.blocks[0];
	const String indent = SourceText::line_indent(p_css, first.span.begin);
	String text = format_percent(p_fraction) + " {";
	if (multi_line) {
		text += eol;
		for (const StyleProperty &d : p_declarations) {
			text += indent + unit + d.name + ": " + d.value + ";" + eol;
		}
		text += indent + "}";
	} else {
		for (const StyleProperty &d : p_declarations) {
			text += " " + d.name + ": " + d.value + ";";
		}
		text += " }";
	}
	// Before the first block that is later; otherwise after the last.
	int later = -1;
	for (int i = 0; i < p_rule.blocks.size(); i++) {
		float lowest = 2.0f;
		for (float o : p_rule.blocks[i].offsets) {
			lowest = MIN(lowest, o);
		}
		if (lowest > p_fraction) {
			later = i;
			break;
		}
	}
	Vector<SourceEdit> edits;
	if (later >= 0) {
		const SourceSpan &s = p_rule.blocks[later].span;
		if (SourceText::only_space_before_on_line(p_css, s.begin)) {
			const int at = SourceText::line_start(p_css, s.begin);
			edits.push_back(SourceEdit(at, at, SourceText::line_indent(p_css, s.begin) + text + eol));
		} else {
			edits.push_back(SourceEdit(s.begin, s.begin, text + " "));
		}
	} else {
		const SourceSpan &s = p_rule.blocks[p_rule.blocks.size() - 1].span;
		if (SourceText::only_space_after_on_line(p_css, s.end) && SourceText::only_space_before_on_line(p_css, s.begin)) {
			const int at = SourceText::next_line_start(p_css, s.end);
			edits.push_back(SourceEdit(at, at, SourceText::line_indent(p_css, s.begin) + text + eol));
		} else {
			edits.push_back(SourceEdit(s.end, s.end, " " + text));
		}
	}
	return edits;
}

Vector<SourceEdit> KeyframesSource::remove_block(const String &p_css, const KeyframesRule &p_rule, int p_block, String *r_error) {
	if (p_block < 0 || p_block >= p_rule.blocks.size() || !valid_span(p_css, p_rule.blocks[p_block].span)) {
		return failed(r_error, "No such keyframe.");
	}
	if (p_rule.blocks.size() < 2) {
		return failed(r_error, "An animation needs at least one keyframe.");
	}
	int b = p_rule.blocks[p_block].span.begin, e = p_rule.blocks[p_block].span.end;
	Vector<SourceEdit> edits;
	if (SourceText::only_space_before_on_line(p_css, b) && SourceText::only_space_after_on_line(p_css, e)) {
		edits.push_back(SourceEdit(SourceText::line_start(p_css, b), SourceText::next_line_start(p_css, e), String()));
	} else {
		while (b > 0 && (p_css[b - 1] == ' ' || p_css[b - 1] == '\t')) {
			b--;
		}
		edits.push_back(SourceEdit(b, e, String()));
	}
	return edits;
}

} // namespace HtmlUI
