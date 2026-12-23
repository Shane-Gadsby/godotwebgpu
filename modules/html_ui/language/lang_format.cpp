/**************************************************************************/
/*  lang_format.cpp                                                       */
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

#include "lang_format.h"

#include "../editor/source_edit.h"
#include "lang_format_internal.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"

namespace HtmlUI {

using namespace LangFormatInternal;

// ---- The result ----

int LangFormatResult::map_offset(int p_offset) const {
	// With line ranges the text outside the pieces is as it was, moved by what the pieces before it grew by.
	int shift_before = 0;
	const LangFormatPiece *inside = nullptr;
	for (const LangFormatPiece &piece : pieces) {
		if (p_offset < piece.src_begin) {
			return p_offset + shift_before;
		}
		if (p_offset < piece.src_end) {
			inside = &piece;
			break;
		}
		shift_before = piece.text_end - piece.src_end;
	}
	if (!pieces.is_empty() && !inside) {
		return p_offset + shift_before;
	}
	if (anchors.is_empty()) {
		return inside ? inside->text_begin : 0;
	}
	// The last anchor that starts at or before the offset.
	int lo = 0;
	int hi = anchors.size() - 1;
	int found = -1;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		if (anchors[mid].src <= p_offset) {
			found = mid;
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	int out = 0;
	if (found < 0) {
		out = anchors[0].out;
	} else {
		const LangFormatAnchor &a = anchors[found];
		if (p_offset <= a.src + a.length) {
			out = a.out + (p_offset - a.src);
		} else if (found + 1 < anchors.size() && gap_breaks.has(found)) {
			out = anchors[found + 1].out;
		} else {
			out = a.out + a.length;
		}
	}
	if (inside) {
		return CLAMP(out, inside->text_begin, inside->text_end);
	}
	return out;
}

namespace {

struct Vector2iSort {
	bool operator()(const Vector2i &p_a, const Vector2i &p_b) const { return p_a.x < p_b.x || (p_a.x == p_b.x && p_a.y < p_b.y); }
};

int leading_columns(const String &p_text, int p_line_begin, const LangFormatOptions &p_options) {
	int w = 0;
	for (int i = p_line_begin; i < p_text.length(); i++) {
		if (p_text[i] == ' ') {
			w++;
		} else if (p_text[i] == '\t') {
			w += p_options.tab_width;
		} else {
			break;
		}
	}
	return w;
}

bool blank_line(const String &p_text, int p_line_begin) {
	for (int i = p_line_begin; i < p_text.length() && p_text[i] != '\n'; i++) {
		if (p_text[i] != ' ' && p_text[i] != '\t' && p_text[i] != '\r') {
			return false;
		}
	}
	return true;
}

// How many columns the lines of a piece move: the line that holds the piece (the nearest line above it in the layout that is less
// indented than the piece's first line) is at some column in the layout and at another in the text, and the piece follows the text.
int _range_indent_shift(const String &p_src, const String &p_out, const Vector<LangFormatAnchor> &p_anchors, int p_first_anchor, int p_out_begin, const LangFormatOptions &p_options) {
	const int first_line = SourceText::line_start(p_out, p_out_begin);
	const int first_width = leading_columns(p_out, first_line, p_options);
	int line = first_line;
	while (line > 0) {
		// The line above: its start.
		const int above = SourceText::line_start(p_out, line - 1);
		line = above;
		if (blank_line(p_out, above)) {
			continue;
		}
		if (leading_columns(p_out, above, p_options) >= first_width) {
			continue;
		}
		// The holder. Its first anchor gives the same line in the text.
		int line_end = p_out.find_char('\n', above);
		line_end = line_end < 0 ? p_out.length() : line_end;
		for (int i = p_first_anchor - 1; i >= 0; i--) {
			const LangFormatAnchor &a = p_anchors[i];
			if (a.out >= above && a.out < line_end) {
				const int src_line = SourceText::line_start(p_src, a.src);
				return leading_columns(p_src, src_line, p_options) - leading_columns(p_out, above, p_options);
			}
			if (a.out < above) {
				break;
			}
		}
		return 0;
	}
	return 0;
}

String make_indent(int p_columns, const LangFormatOptions &p_options) {
	p_columns = MAX(p_columns, 0);
	if (p_options.indent.contains("\t") && p_options.tab_width > 0) {
		return String("\t").repeat(p_columns / p_options.tab_width) + String(" ").repeat(p_columns % p_options.tab_width);
	}
	return String(" ").repeat(p_columns);
}

// The text of a piece with the indentation of its lines moved by p_shift columns (the first line's only when the piece starts a
// line), and the piece's anchors, with their out offsets relative to the new text.
String _shift_indentation(const String &p_text, bool p_first_line_starts, int p_shift, const LangFormatOptions &p_options, const Vector<LangFormatAnchor> &p_anchors, int p_first, int p_last, int p_out_begin, Vector<LangFormatAnchor> &r_anchors) {
	String result;
	int moved = 0; // How much the text so far grew against p_text.
	int line_begin = 0;
	int next_anchor = p_first;
	while (line_begin <= p_text.length()) {
		int line_end = p_text.find_char('\n', line_begin);
		const bool last_line = line_end < 0;
		line_end = last_line ? p_text.length() : line_end;
		int content = line_begin;
		while (content < line_end && (p_text[content] == ' ' || p_text[content] == '\t')) {
			content++;
		}
		const bool shifted = p_shift != 0 && (line_begin > 0 || p_first_line_starts) && content < line_end;
		String indent = p_text.substr(line_begin, content - line_begin);
		if (shifted) {
			indent = make_indent(leading_columns(p_text, line_begin, p_options) + p_shift, p_options);
		}
		result += indent;
		const int grow = indent.length() - (content - line_begin);
		// The anchors on this line move by what the earlier lines grew, and by this one's growth when they are past the indentation.
		while (next_anchor <= p_last && p_anchors[next_anchor].out - p_out_begin < (last_line ? p_text.length() + 1 : line_end + 1)) {
			LangFormatAnchor a = p_anchors[next_anchor];
			const int at = a.out - p_out_begin;
			a.out = at + moved + (at >= content ? grow : 0);
			r_anchors.push_back(a);
			next_anchor++;
		}
		moved += grow;
		result += p_text.substr(content, line_end - content);
		if (last_line) {
			break;
		}
		result += "\n";
		line_begin = line_end + 1;
	}
	return result;
}

} // namespace

LangFormatResult lang_format(const LangDocument &p_doc, const LangFormatOptions &p_options, const Vector<Vector2i> &p_line_ranges) {
	LangFormatResult result;
	const String &src = p_doc.get_text();
	if (p_doc.get_file_kind() != FILE_HTML && p_doc.get_file_kind() != FILE_CSS) {
		result.error = ERR_UNAVAILABLE;
		result.message = "only .html, .htm and .css files can be formatted";
		return result;
	}

	LangFormatOptions options = p_options;
	if (options.eol.is_empty()) {
		options.eol = SourceText::detect_eol(src);
	}
	FormatWriter writer(src, options);
	writer.eol = options.eol;

	String error;
	int error_offset = -1;
	if (p_doc.get_file_kind() == FILE_HTML) {
		format_html(p_doc, options, writer, error, error_offset);
	} else {
		Vector<LangToken> tokens;
		for (const LangToken &t : p_doc.get_tokens()) {
			if (t.region == 0) {
				tokens.push_back(t);
			}
		}
		CssFormatter css(src, options, writer, tokens, 0);
		if (!css.run(0)) {
			error = css.error;
			error_offset = css.error_offset;
		}
	}
	if (!error.is_empty()) {
		result.error = ERR_PARSE_ERROR;
		result.message = "cannot format: " + error;
		result.line = p_doc.get_lines().position_at(CLAMP(error_offset, 0, src.length())).line + 1;
		return result;
	}

	writer.finish();
	String out = writer.out;
	bool final_newline = src.length() > 0 && (src[src.length() - 1] == '\n' || src[src.length() - 1] == '\r');
	if (options.final_newline == 0) {
		final_newline = false;
	} else if (options.final_newline == 1) {
		final_newline = true;
	}
	// (A text that ends inside a comment with no end is written as it is, line break and all: the file already ends in one then, and adding
	// another made every Reformat Code add a blank line at the end; found by the text tools fuzz target, task 619.)
	if (final_newline && !out.is_empty() && !out.ends_with("\n")) {
		out += options.eol;
	}

	// Only white space (and a hex colour's case) may differ from what was read.
	const bool lower = options.hex_case != HEX_CASE_KEEP;
	const String before = strip_space(src, lower);
	const String after = strip_space(out, lower);
	if (before != after) {
		int at = 0;
		while (at < before.length() && at < after.length() && before[at] == after[at]) {
			at++;
		}
		result.error = ERR_BUG;
		result.message = vformat("cannot format: the result would not read the same, so the file was left as it is (it differs at `%s` against `%s`)", before.substr(MAX(at - 10, 0), 30), after.substr(MAX(at - 10, 0), 30));
		return result;
	}

	result.anchors = writer.anchors;
	for (int i = 0; i + 1 < result.anchors.size(); i++) {
		const LangFormatAnchor &a = result.anchors[i];
		if (measure_gap(src, a.src + a.length, result.anchors[i + 1].src).newlines > 0) {
			result.gap_breaks.insert(i);
		}
	}

	if (p_line_ranges.is_empty()) {
		result.text = out;
		result.changed = out != src;
		return result;
	}

	// Only the lines asked for. Each range is laid out by itself: the pieces between the first and last anchor on its lines are replaced
	// by what the whole file's layout made of them, and everything else stays as it was. The indentation is Rider's: the lines of a
	// piece sit under the line of the element or rule that holds them as that line is in the text now, not as the whole file would
	// have it (a misindented parent keeps its children relative to it).
	const LineIndex &lines = p_doc.get_lines();
	Vector<Vector2i> ranges;
	for (const Vector2i &r : p_line_ranges) {
		ranges.push_back(Vector2i(CLAMP(MIN(r.x, r.y) - 1, 0, lines.get_line_count() - 1), CLAMP(MAX(r.x, r.y) - 1, 0, lines.get_line_count() - 1)));
	}
	ranges.sort_custom<Vector2iSort>();
	Vector<Vector2i> merged_ranges; // Overlapping or touching ranges are one.
	for (const Vector2i &r : ranges) {
		if (!merged_ranges.is_empty() && r.x <= merged_ranges[merged_ranges.size() - 1].y + 1) {
			merged_ranges.write[merged_ranges.size() - 1].y = MAX(merged_ranges[merged_ranges.size() - 1].y, r.y);
		} else {
			merged_ranges.push_back(r);
		}
	}

	Vector<LangFormatPiece> pieces;
	Vector<LangFormatAnchor> piece_anchors;
	Vector<int> piece_first_anchor; // Where the anchors of each piece start in piece_anchors.
	for (const Vector2i &r : merged_ranges) {
		const int range_begin = lines.get_line_start(r.x);
		const int range_end = lines.get_line_end(r.y, src);
		int first = -1;
		int last = -1;
		for (int i = 0; i < result.anchors.size(); i++) {
			const LangFormatAnchor &a = result.anchors[i];
			if (a.src >= range_begin && a.src + a.length <= range_end) {
				if (first < 0) {
					first = i;
				}
				last = i;
			}
		}
		if (first < 0) {
			continue;
		}
		const LangFormatAnchor &fa = result.anchors[first];
		const LangFormatAnchor &la = result.anchors[last];
		int src_begin = fa.src;
		if (SourceText::only_space_before_on_line(src, src_begin)) {
			src_begin = SourceText::line_start(src, src_begin);
		}
		int out_begin = fa.out;
		const bool at_line_start = SourceText::only_space_before_on_line(out, out_begin);
		if (at_line_start) {
			out_begin = SourceText::line_start(out, out_begin);
		}
		const int src_end = la.src + la.length;
		const int out_end = la.out + la.length;
		if (!pieces.is_empty() && src_begin < pieces[pieces.size() - 1].src_end) {
			continue; // Reached into the previous piece: it is already laid out.
		}

		// The indentation of the line the piece starts on is moved by as much as its holder's line is in the text against the layout.
		const int shift = _range_indent_shift(src, out, result.anchors, first, out_begin, options);
		// In a style sheet the white space before the piece is Rider's too: a rule gets its blank line before it as well as after.
		bool starts_line = at_line_start;
		if (p_doc.get_file_kind() == FILE_CSS && at_line_start && first > 0) {
			const LangFormatAnchor &previous = result.anchors[first - 1];
			const int previous_end = previous.src + previous.length;
			if (previous_end >= (pieces.is_empty() ? 0 : pieces[pieces.size() - 1].src_end) && previous_end <= src_begin && measure_gap(src, previous_end, src_begin).clean) {
				src_begin = previous_end;
				out_begin = previous.out + previous.length;
				starts_line = false;
			}
		}
		LangFormatPiece piece;
		piece.src_begin = src_begin;
		piece.src_end = src_end;
		piece_first_anchor.push_back(piece_anchors.size());
		String text = out.substr(out_begin, out_end - out_begin);
		piece.text = _shift_indentation(text, starts_line, shift, options, result.anchors, first, last, out_begin, piece_anchors);
		pieces.push_back(piece);
	}
	piece_first_anchor.push_back(piece_anchors.size());
	if (pieces.is_empty()) {
		result.text = src;
		result.anchors.clear();
		return result;
	}

	// The text: the source with each piece replaced; and where each piece's text begins in it.
	String text;
	int cursor = 0;
	for (int i = 0; i < pieces.size(); i++) {
		LangFormatPiece &piece = pieces.write[i];
		text += src.substr(cursor, piece.src_begin - cursor);
		piece.text_begin = text.length();
		text += piece.text;
		piece.text_end = text.length();
		for (int k = piece_first_anchor[i]; k < piece_first_anchor[i + 1]; k++) {
			piece_anchors.write[k].out += piece.text_begin; // The anchors' out offsets are relative to their piece's text so far.
		}
		cursor = piece.src_end;
	}
	text += src.substr(cursor);
	result.text = text;
	result.changed = text != src;
	result.pieces = pieces;
	result.anchors = piece_anchors;
	result.gap_breaks.clear();
	for (int i = 0; i + 1 < result.anchors.size(); i++) {
		const LangFormatAnchor &a = result.anchors[i];
		if (measure_gap(src, a.src + a.length, result.anchors[i + 1].src).newlines > 0) {
			result.gap_breaks.insert(i);
		}
	}
	return result;
}

// ---- .editorconfig ----

namespace {

void expand_braces(const String &p_pattern, Vector<String> &r_out) {
	const int open = p_pattern.find_char('{');
	if (open < 0) {
		r_out.push_back(p_pattern);
		return;
	}
	int depth = 0;
	int close = -1;
	Vector<int> commas;
	for (int i = open; i < p_pattern.length(); i++) {
		if (p_pattern[i] == '{') {
			depth++;
		} else if (p_pattern[i] == '}') {
			depth--;
			if (depth == 0) {
				close = i;
				break;
			}
		} else if (p_pattern[i] == ',' && depth == 1) {
			commas.push_back(i);
		}
	}
	if (close < 0) {
		r_out.push_back(p_pattern);
		return;
	}
	const String head = p_pattern.substr(0, open);
	const String tail = p_pattern.substr(close + 1);
	int from = open + 1;
	commas.push_back(close);
	for (int c : commas) {
		expand_braces(head + p_pattern.substr(from, c - from) + tail, r_out);
		from = c + 1;
	}
}

bool glob_match(const String &p_pattern, int p_pi, const String &p_text, int p_ti) {
	while (p_pi < p_pattern.length()) {
		const char32_t c = p_pattern[p_pi];
		if (c == '*') {
			const bool deep = p_pi + 1 < p_pattern.length() && p_pattern[p_pi + 1] == '*';
			const int next = p_pi + (deep ? 2 : 1);
			for (int t = p_ti; t <= p_text.length(); t++) {
				if (glob_match(p_pattern, next, p_text, t)) {
					return true;
				}
				if (t < p_text.length() && p_text[t] == '/' && !deep) {
					break;
				}
			}
			return false;
		}
		if (p_ti >= p_text.length()) {
			return false;
		}
		if (c == '?') {
			if (p_text[p_ti] == '/') {
				return false;
			}
		} else if (c == '[') {
			const int close = p_pattern.find_char(']', p_pi + 1);
			if (close < 0) {
				return false;
			}
			String set = p_pattern.substr(p_pi + 1, close - p_pi - 1);
			bool negate = false;
			if (set.begins_with("!")) {
				negate = true;
				set = set.substr(1);
			}
			bool in_set = false;
			for (int i = 0; i < set.length(); i++) {
				if (i + 2 < set.length() && set[i + 1] == '-') {
					in_set = in_set || (p_text[p_ti] >= set[i] && p_text[p_ti] <= set[i + 2]);
					i += 2;
				} else {
					in_set = in_set || set[i] == p_text[p_ti];
				}
			}
			if (in_set == negate) {
				return false;
			}
			p_pi = close;
		} else if (c != p_text[p_ti]) {
			return false;
		}
		p_pi++;
		p_ti++;
	}
	return p_ti == p_text.length();
}

// Does an .editorconfig section header match a file: a pattern with a slash is anchored to the file's folder, one without matches
// the name anywhere below it.
bool section_matches(const String &p_header, const String &p_relative_path) {
	Vector<String> patterns;
	expand_braces(p_header, patterns);
	for (String pattern : patterns) {
		if (pattern.contains("/")) {
			if (pattern.begins_with("/")) {
				pattern = pattern.substr(1);
			}
			if (glob_match(pattern, 0, p_relative_path, 0)) {
				return true;
			}
		} else if (glob_match(pattern, 0, p_relative_path.get_file(), 0)) {
			return true;
		}
	}
	return false;
}

} // namespace

String lang_format_editorconfig_keys() {
	return "indent_style = tab | space\n"
		   "indent_size = <n> | tab\n"
		   "tab_width = <n>\n"
		   "max_line_length = <n> | off (where text and attributes wrap)\n"
		   "end_of_line = lf | crlf\n"
		   "insert_final_newline = true | false\n"
		   "html_blank_lines_max = <n> (blank lines kept between things in HTML, default 2)\n"
		   "css_blank_lines_max = <n> (blank lines kept between things in CSS, default 2)\n"
		   "css_blank_lines_between_rules_min = <n> (blank lines added after a rule, default 1)\n"
		   "html_do_not_indent_children_of = <tag list> (default html, body, thead, tbody, tfoot)\n"
		   "html_inline_elements = <tag list> (Rider's inline elements)\n"
		   "html_dont_break_if_inline_content = <tag list> (default title, h1 to h6, p)\n"
		   "html_keep_whitespaces_inside = <tag list> (default span, pre, textarea)\n"
		   "html_insert_new_line_before = <tag list> (default body, div, p, form, h1, h2, h3)\n"
		   "html_remove_new_line_before = <tag list> (default br)\n"
		   "html_keep_line_breaks = true | false (default true)\n"
		   "html_keep_line_breaks_in_text = true | false (default true)\n"
		   "html_align_attributes = true | false (default true)\n"
		   "embedded_indent_size = <n> (spaces a <script> or <style> body is indented by, default 4 as in Rider; 0 follows the HTML's indent)\n"
		   "html_render_safe = true | false (default true: white space that would show on the page is not added or removed)\n"
		   "continuation_indent_size = <n> (columns, default 8)\n"
		   "css_hex_color_case = keep | lower | upper (default keep)\n";
}

LangFormatOptions lang_format_options_for_path(const String &p_path, const LangFormatOptions &p_defaults) {
	LangFormatOptions options = p_defaults;
	String path = p_path;
	if (ProjectSettings::get_singleton() && (path.begins_with("res://") || path.begins_with("user://"))) {
		path = ProjectSettings::get_singleton()->globalize_path(path);
	}
	path = path.simplify_path();

	// The .editorconfig files from the nearest folder up to the first with `root = true`.
	Vector<String> files;
	String dir = path.get_base_dir();
	while (true) {
		const String candidate = dir.path_join(".editorconfig");
		if (FileAccess::exists(candidate)) {
			files.push_back(candidate);
			const String text = FileAccess::get_file_as_string(candidate);
			bool root = false;
			for (const String &raw : text.split("\n")) {
				const String line = raw.strip_edges();
				if (line.begins_with("[")) {
					break;
				}
				const int eq = line.find_char('=');
				if (eq > 0 && line.substr(0, eq).strip_edges().to_lower() == "root" && line.substr(eq + 1).strip_edges().to_lower() == "true") {
					root = true;
				}
			}
			if (root) {
				break;
			}
		}
		const String parent = dir.get_base_dir();
		if (parent == dir || parent.is_empty()) {
			break;
		}
		dir = parent;
	}

	// Farthest first, so the nearest file has the last word.
	HashMap<String, String> values;
	for (int f = files.size() - 1; f >= 0; f--) {
		const String config_dir = files[f].get_base_dir();
		String relative = path;
		if (path.begins_with(config_dir)) {
			relative = path.substr(config_dir.length());
			if (relative.begins_with("/")) {
				relative = relative.substr(1);
			}
		}
		bool in_match = false;
		for (const String &raw : FileAccess::get_file_as_string(files[f]).split("\n")) {
			const String line = raw.strip_edges();
			if (line.is_empty() || line.begins_with("#") || line.begins_with(";")) {
				continue;
			}
			if (line.begins_with("[") && line.ends_with("]")) {
				in_match = section_matches(line.substr(1, line.length() - 2), relative);
				continue;
			}
			const int eq = line.find_char('=');
			if (in_match && eq > 0) {
				values[line.substr(0, eq).strip_edges().to_lower()] = line.substr(eq + 1).strip_edges().to_lower();
			}
		}
	}

	String style;
	int size = -1;
	int tab_width = -1;
	for (const KeyValue<String, String> &kv : values) {
		if (kv.key == "indent_style") {
			style = kv.value;
		} else if (kv.key == "indent_size") {
			size = kv.value == "tab" ? -2 : kv.value.to_int();
		} else if (kv.key == "tab_width") {
			tab_width = kv.value.to_int();
		} else {
			lang_format_set_option(options, kv.key, kv.value);
		}
	}
	if (tab_width > 0) {
		options.tab_width = tab_width;
	} else if (size > 0) {
		options.tab_width = size;
	}
	if (style == "tab") {
		options.indent = "\t";
	} else if (style == "space" || (size > 0 && options.indent != "\t")) {
		const int width = size > 0 ? size : (options.indent == "\t" ? options.tab_width : options.indent.length());
		options.indent = String(" ").repeat(MAX(width, 1));
	}
	return options;
}

bool lang_format_set_option(LangFormatOptions &r_options, const String &p_key, const String &p_value) {
	if (p_key == "max_line_length") {
		r_options.max_line_length = p_value == "off" ? 0 : MAX(p_value.to_int(), 0);
	} else if (p_key == "end_of_line") {
		r_options.eol = p_value == "crlf" ? "\r\n" : (p_value == "lf" ? "\n" : r_options.eol);
	} else if (p_key == "insert_final_newline") {
		r_options.final_newline = p_value == "true" ? 1 : 0;
	} else if (p_key == "html_blank_lines_max") {
		r_options.html_blank_lines_max = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "css_blank_lines_max") {
		r_options.css_blank_lines_max = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "css_blank_lines_between_rules_min") {
		r_options.css_blank_lines_between_rules_min = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "html_do_not_indent_children_of") {
		r_options.html_no_indent_children = p_value;
	} else if (p_key == "html_inline_elements") {
		r_options.html_inline_elements = p_value;
	} else if (p_key == "html_dont_break_if_inline_content") {
		r_options.html_dont_break_if_inline_content = p_value;
	} else if (p_key == "html_keep_whitespaces_inside") {
		r_options.html_keep_whitespaces_inside = p_value;
	} else if (p_key == "html_insert_new_line_before") {
		r_options.html_insert_new_line_before = p_value;
	} else if (p_key == "html_remove_new_line_before") {
		r_options.html_remove_new_line_before = p_value;
	} else if (p_key == "html_keep_line_breaks") {
		r_options.html_keep_line_breaks = p_value == "true";
	} else if (p_key == "html_keep_line_breaks_in_text") {
		r_options.html_keep_line_breaks_in_text = p_value == "true";
	} else if (p_key == "html_align_attributes") {
		r_options.html_align_attributes = p_value == "true";
	} else if (p_key == "embedded_indent_size") {
		r_options.embedded_indent_size = CLAMP(p_value.to_int(), 0, 16);
	} else if (p_key == "html_render_safe") {
		r_options.html_render_safe = p_value != "false";
	} else if (p_key == "continuation_indent_size") {
		r_options.continuation_indent = CLAMP(p_value.to_int(), 0, 40);
	} else if (p_key == "css_hex_color_case") {
		r_options.hex_case = p_value == "lower" ? HEX_CASE_LOWER : (p_value == "upper" ? HEX_CASE_UPPER : HEX_CASE_KEEP);
	} else {
		return false;
	}
	return true;
}

} // namespace HtmlUI
