/**************************************************************************/
/*  lang_embedded.cpp                                                     */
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

#include "lang_embedded.h"

#include "lang_document.h"

#include "core/templates/hash_map.h"

namespace HtmlUI {

namespace {

bool is_word_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c > 127;
}

bool is_word(char32_t c) {
	return is_word_start(c) || (c >= '0' && c <= '9');
}

bool is_blank(char32_t c) {
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool is_name_char(char32_t c) {
	return is_word(c) || c == '-';
}

int hex_value(char32_t c) {
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

// The first character that is not white space before p_at (0 for none).
char32_t last_significant_before(const String &p_text, int p_at) {
	int j = p_at - 1;
	while (j >= 0 && is_blank(p_text[j])) {
		j--;
	}
	return j >= 0 ? p_text[j] : 0;
}

char32_t first_significant_from(const String &p_text, int p_at) {
	int j = p_at;
	while (j < p_text.length() && is_blank(p_text[j])) {
		j++;
	}
	return j < p_text.length() ? p_text[j] : 0;
}

int skip_line(const String &p_text, int p_at) {
	int i = p_at;
	while (i < p_text.length() && p_text[i] != '\n') {
		i++;
	}
	return i;
}

} // namespace

// ---- String literals ----

bool LangDecodedString::map_range(const LangRange &p_decoded, LangRange &r_file) const {
	if (!p_decoded.is_valid() || p_decoded.length() == 0 || p_decoded.end > text.length()) {
		return false;
	}
	for (int i = p_decoded.begin; i < p_decoded.end; i++) {
		if (!plain[i] || offsets[i] != offsets[p_decoded.begin] + (i - p_decoded.begin)) {
			return false;
		}
	}
	r_file = LangRange(offsets[p_decoded.begin], offsets[p_decoded.end - 1] + 1);
	return true;
}

bool lang_read_string_literal(const String &p_text, int p_quote_at, bool p_multiline, bool p_raw, LangDecodedString &r_out) {
	const int n = p_text.length();
	if (p_quote_at < 0 || p_quote_at >= n) {
		return false;
	}
	const char32_t q = p_text[p_quote_at];
	if (q != '"' && q != '\'') {
		return false;
	}
	const bool triple = p_quote_at + 2 < n && p_text[p_quote_at + 1] == q && p_text[p_quote_at + 2] == q;
	const bool multiline = p_multiline || triple;
	r_out = LangDecodedString();
	r_out.begin = p_quote_at;
	int i = p_quote_at + (triple ? 3 : 1);
	const auto push = [&](char32_t p_char, int p_offset, bool p_plain) {
		r_out.text += String::chr(p_char);
		r_out.offsets.push_back(p_offset);
		r_out.plain.push_back(p_plain ? 1 : 0);
	};
	while (i < n) {
		const char32_t c = p_text[i];
		if (triple) {
			if (c == q && i + 2 < n && p_text[i + 1] == q && p_text[i + 2] == q) {
				r_out.closed = true;
				r_out.end = i + 3;
				return true;
			}
		} else if (c == q) {
			r_out.closed = true;
			r_out.end = i + 1;
			return true;
		}
		if (c == '\n' && !multiline) {
			break;
		}
		if (c == '\\' && !p_raw && i + 1 < n) {
			const char32_t e = p_text[i + 1];
			int used = 2;
			char32_t out = e;
			bool skip = false;
			switch (e) {
				case 'n':
					out = '\n';
					break;
				case 't':
					out = '\t';
					break;
				case 'r':
					out = '\r';
					break;
				case 'a':
					out = 7;
					break;
				case 'b':
					out = 8;
					break;
				case 'f':
					out = 12;
					break;
				case 'v':
					out = 11;
					break;
				case '\n':
					skip = true; // A line continuation.
					break;
				case 'u':
				case 'U': {
					const int digits = e == 'u' ? 4 : 6;
					int value = 0;
					int k = 0;
					for (; k < digits && i + 2 + k < n && hex_value(p_text[i + 2 + k]) >= 0; k++) {
						value = value * 16 + hex_value(p_text[i + 2 + k]);
					}
					if (k == digits) {
						out = value;
						used = 2 + digits;
					}
				} break;
				default:
					break;
			}
			if (!skip) {
				push(out, i, false);
			}
			i += used;
			continue;
		}
		push(c, i, true);
		i++;
	}
	r_out.end = i;
	return true;
}

// ---- Scripts ----

namespace {

struct CallSpec {
	const char *name;
	int arg;
	LangEmbeddedKind kind;
};

const CallSpec call_specs[] = {
	{ "query_selector", 0, EMBED_SELECTOR },
	{ "query_selector_all", 0, EMBED_SELECTOR },
	{ "matches", 0, EMBED_SELECTOR },
	{ "closest", 0, EMBED_SELECTOR },
	{ "get_element_by_id", 0, EMBED_ID },
	{ "add_class", 0, EMBED_CLASS },
	{ "remove_class", 0, EMBED_CLASS },
	{ "toggle_class", 0, EMBED_CLASS },
	{ "has_class", 0, EMBED_CLASS },
	{ "set_style", 0, EMBED_CUSTOM_PROPERTY },
	{ "get_style", 0, EMBED_CUSTOM_PROPERTY },
	{ "get_computed_style", 0, EMBED_CUSTOM_PROPERTY },
	{ "get_computed_style", 1, EMBED_CUSTOM_PROPERTY },
	{ "has_stylesheet_variable", 0, EMBED_CUSTOM_PROPERTY },
	{ "get_stylesheet_variable", 0, EMBED_CUSTOM_PROPERTY },
	{ "set_theme_override_link", 2, EMBED_VARIABLE_EXPRESSION },
	{ "create_element", 0, EMBED_COMPONENT_TAG },
	{ "register_component", 0, EMBED_COMPONENT_TAG },
	{ "register_component", 1, EMBED_PATH }, // The template file: a rename of the file or of the tag changes it too (task 315).
	{ "load_html_string", 0, EMBED_HTML },
	{ "add_stylesheet_string", 0, EMBED_CSS },
};

struct Frame {
	bool is_call = false;
	String call;
	int arg = 0;
	String first_string; // set_attribute("class", ...): the attribute named by the first argument.
};

} // namespace

void lang_scan_script_strings(const String &p_text, Vector<LangStringUse> &r_uses) {
	const int n = p_text.length();
	Vector<Frame> stack;
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '#' || (c == '/' && i + 1 < n && p_text[i + 1] == '/')) {
			i = skip_line(p_text, i);
			continue;
		}
		if (c == '"' || c == '\'') {
			// r"..." is raw: no escapes.
			const bool raw = i > 0 && p_text[i - 1] == 'r' && (i < 2 || !is_word(p_text[i - 2]));
			const char32_t before = last_significant_before(p_text, raw ? i - 1 : i);
			LangDecodedString s;
			if (!lang_read_string_literal(p_text, i, false, raw, s)) {
				i++;
				continue;
			}
			if (s.closed && !stack.is_empty() && stack[stack.size() - 1].is_call && (before == '(' || before == ',')) {
				const char32_t after = first_significant_from(p_text, s.end);
				Frame &f = stack.write[stack.size() - 1];
				if (after == ',' || after == ')') {
					bool found = false;
					LangEmbeddedKind kind = EMBED_SELECTOR;
					for (const CallSpec &spec : call_specs) {
						if (f.arg == spec.arg && f.call == spec.name) {
							kind = spec.kind;
							found = true;
							break;
						}
					}
					if (f.call == "set_attribute") {
						if (f.arg == 1 && f.first_string == "class") {
							kind = EMBED_CLASS_LIST;
							found = true;
						} else if (f.arg == 1 && f.first_string == "id") {
							kind = EMBED_ID;
							found = true;
						}
					}
					if (f.arg == 0) {
						f.first_string = s.text;
					}
					if (found) {
						LangStringUse use;
						use.kind = kind;
						use.str = s;
						use.call = f.call;
						r_uses.push_back(use);
					}
				}
			}
			i = MAX(s.end, i + 1);
			continue;
		}
		switch (c) {
			case '(': {
				int j = i - 1;
				while (j >= 0 && (p_text[j] == ' ' || p_text[j] == '\t')) {
					j--;
				}
				const int name_end = j + 1;
				while (j >= 0 && is_word(p_text[j])) {
					j--;
				}
				Frame f;
				f.call = p_text.substr(j + 1, name_end - (j + 1));
				f.is_call = !f.call.is_empty() && is_word_start(f.call[0]);
				stack.push_back(f);
			} break;
			case '[':
			case '{':
				stack.push_back(Frame());
				break;
			case ')':
			case ']':
			case '}':
				if (!stack.is_empty()) {
					stack.resize(stack.size() - 1);
				}
				break;
			case ',':
				if (!stack.is_empty()) {
					stack.write[stack.size() - 1].arg++;
				}
				break;
			default:
				break;
		}
		i++;
	}
}

// ---- Scenes ----

namespace {

// `key="value"` inside a section header: the value, empty when there is none.
String header_attribute(const String &p_line, const String &p_key) {
	const String needle = " " + p_key + "=\"";
	const int at = p_line.find(needle);
	if (at < 0) {
		return String();
	}
	const int begin = at + needle.length();
	const int end = p_line.find_char('"', begin);
	return end < 0 ? String() : p_line.substr(begin, end - begin);
}

// `ExtResource("id")` as the value of `key = ...` on a property line: the id, empty when the line is another property.
String property_ext_resource(const String &p_line, const String &p_key) {
	if (!p_line.begins_with(p_key)) {
		return String();
	}
	const String rest = p_line.substr(p_key.length()).strip_edges();
	if (!rest.begins_with("=")) {
		return String();
	}
	const String value = rest.substr(1).strip_edges();
	if (!value.begins_with("ExtResource(\"")) {
		return String();
	}
	const int begin = 13;
	const int end = value.find_char('"', begin);
	return end < 0 ? String() : value.substr(begin, end - begin);
}

} // namespace

void lang_scan_scene_screens(const String &p_text, Vector<LangSceneScreen> &r_screens) {
	if (!p_text.contains("document")) {
		return;
	}
	HashMap<String, String> resources; // id -> path
	struct NodeInfo {
		bool root = false;
		String script_id;
		String document_id;
	};
	Vector<NodeInfo> nodes;
	bool in_node = false;
	const Vector<String> lines = p_text.split("\n");
	for (const String &raw : lines) {
		const String line = raw.strip_edges(false, true);
		if (line.begins_with("[")) {
			in_node = false;
			if (line.begins_with("[ext_resource")) {
				const String id = header_attribute(line, "id");
				const String path = header_attribute(line, "path");
				if (!id.is_empty() && !path.is_empty()) {
					resources[id] = path;
				}
			} else if (line.begins_with("[node ")) {
				NodeInfo info;
				info.root = header_attribute(line, "parent").is_empty();
				nodes.push_back(info);
				in_node = true;
			}
			continue;
		}
		if (!in_node || nodes.is_empty()) {
			continue;
		}
		const String script = property_ext_resource(line, "script");
		if (!script.is_empty()) {
			nodes.write[nodes.size() - 1].script_id = script;
		}
		const String document = property_ext_resource(line, "document");
		if (!document.is_empty()) {
			nodes.write[nodes.size() - 1].document_id = document;
		}
	}
	String owner_script;
	for (const NodeInfo &n : nodes) {
		if (n.root && resources.has(n.script_id)) {
			owner_script = resources[n.script_id];
			break;
		}
	}
	for (const NodeInfo &n : nodes) {
		if (!resources.has(n.document_id)) {
			continue;
		}
		const String html = resources[n.document_id];
		const String ext = html.get_extension().to_lower();
		if (ext != "html" && ext != "htm") {
			continue;
		}
		LangSceneScreen screen;
		screen.html_path = html;
		screen.view_script = resources.has(n.script_id) ? resources[n.script_id] : String();
		screen.owner_script = owner_script;
		r_screens.push_back(screen);
	}
}

bool lang_scene_has_html_content(const String &p_text) {
	return p_text.contains("HtmlDocument") || p_text.contains("CssStyleSheet") || p_text.contains("theme_override_links");
}

namespace {

// The `key="value"` pairs of a header line such as [ext_resource type="CssStyleSheet" path="res://a.css" id="1"], and its name.
void parse_header(const String &p_text, int p_begin, int p_end, String &r_name, HashMap<String, LangDecodedString> &r_attrs) {
	int i = p_begin + 1;
	const int name_begin = i;
	while (i < p_end && is_word(p_text[i])) {
		i++;
	}
	r_name = p_text.substr(name_begin, i - name_begin);
	while (i < p_end) {
		if (p_text[i] == '"') {
			LangDecodedString skipped;
			lang_read_string_literal(p_text, i, false, false, skipped);
			i = MAX(skipped.end, i + 1);
			continue;
		}
		if (is_word_start(p_text[i])) {
			const int key_begin = i;
			while (i < p_end && is_word(p_text[i])) {
				i++;
			}
			if (i + 1 < p_end && p_text[i] == '=' && p_text[i + 1] == '"') {
				LangDecodedString value;
				lang_read_string_literal(p_text, i + 1, false, false, value);
				r_attrs[p_text.substr(key_begin, i - key_begin)] = value;
				i = MAX(value.end, i + 2);
			}
			continue;
		}
		i++;
	}
}

bool is_style_path(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	return ext == "html" || ext == "htm" || ext == "css";
}

} // namespace

void lang_scan_scene_strings(const String &p_text, Vector<LangStringUse> &r_uses) {
	const int n = p_text.length();
	String current_type;
	String file_type;
	int i = 0;
	bool line_start = true;
	while (i < n) {
		if (line_start) {
			line_start = false;
			const int line_end = skip_line(p_text, i);
			if (p_text[i] == '[') {
				String name;
				HashMap<String, LangDecodedString> attrs;
				parse_header(p_text, i, line_end, name, attrs);
				if (name == "gd_resource" || name == "gd_scene") {
					file_type = attrs.has("type") ? attrs["type"].text : String();
					current_type = String();
				} else if (name == "ext_resource") {
					if (attrs.has("path") && is_style_path(attrs["path"].text)) {
						LangStringUse use;
						use.kind = EMBED_PATH;
						use.str = attrs["path"];
						use.call = "ext_resource";
						r_uses.push_back(use);
					}
				} else if (name == "sub_resource") {
					current_type = attrs.has("type") ? attrs["type"].text : String();
				} else if (name == "resource") {
					current_type = file_type;
				} else {
					current_type = String();
				}
				i = line_end + 1;
				line_start = true;
				continue;
			}
			if ((current_type == "HtmlDocument" || current_type == "CssStyleSheet") && p_text.substr(i, 10) == "source = \"") {
				LangDecodedString s;
				if (lang_read_string_literal(p_text, i + 9, true, false, s)) {
					if (s.closed) {
						LangStringUse use;
						use.kind = current_type == "HtmlDocument" ? EMBED_HTML : EMBED_CSS;
						use.str = s;
						use.call = "source";
						r_uses.push_back(use);
					}
					i = MAX(s.end, i + 10);
					continue;
				}
			}
			if (p_text.substr(i, 22) == "theme_override_links =") {
				// A dictionary of "colors/font_color": "var(--brand)": the values name custom properties.
				int depth = 0;
				int j = i + 22;
				while (j < n) {
					const char32_t c = p_text[j];
					if (c == '"') {
						LangDecodedString s;
						lang_read_string_literal(p_text, j, true, false, s);
						if (depth > 0 && s.closed && s.text.contains("--")) {
							LangStringUse use;
							use.kind = EMBED_VARIABLE_EXPRESSION;
							use.str = s;
							use.call = "theme_override_links";
							r_uses.push_back(use);
						}
						j = MAX(s.end, j + 1);
						continue;
					}
					if (c == '{') {
						depth++;
					} else if (c == '}') {
						depth--;
						if (depth <= 0) {
							j++;
							break;
						}
					} else if (c == '\n' && depth <= 0) {
						break;
					}
					j++;
				}
				i = j;
				continue;
			}
		}
		const char32_t c = p_text[i];
		if (c == '\n') {
			i++;
			line_start = true;
			continue;
		}
		if (c == '"') {
			// Any other string: skipped whole, so a multi-line value never looks like a header.
			LangDecodedString s;
			lang_read_string_literal(p_text, i, true, false, s);
			i = MAX(s.end, i + 1);
			continue;
		}
		i++;
	}
}

// ---- Symbols ----

namespace {

LangSymbol make_symbol(LangSymbolKind p_kind, LangSymbolRole p_role, const String &p_name, const LangRange &p_range, const String &p_detail) {
	LangSymbol s;
	s.kind = p_kind;
	s.role = p_role;
	s.site = SITE_STRING;
	s.name = p_name;
	s.range = p_range;
	s.context = p_range;
	s.detail = p_detail;
	return s;
}

} // namespace

void lang_embedded_symbols(const LangStringUse &p_use, Vector<LangSymbol> &r_symbols) {
	const String &t = p_use.str.text;
	if (t.is_empty()) {
		return;
	}
	const LangDecodedString &str = p_use.str;
	switch (p_use.kind) {
		case EMBED_ID: {
			LangRange file;
			if (t.find_char(' ') < 0 && str.map_range(LangRange(0, t.length()), file)) {
				r_symbols.push_back(make_symbol(SYMBOL_ID, ROLE_USAGE, t, file, p_use.call));
			}
		} break;
		case EMBED_CLASS:
		case EMBED_CLASS_LIST: {
			int i = 0;
			while (i < t.length()) {
				while (i < t.length() && is_blank(t[i])) {
					i++;
				}
				const int begin = i;
				while (i < t.length() && !is_blank(t[i])) {
					i++;
				}
				LangRange file;
				if (i > begin && str.map_range(LangRange(begin, i), file)) {
					r_symbols.push_back(make_symbol(SYMBOL_CLASS, ROLE_USAGE, t.substr(begin, i - begin), file, p_use.call));
				}
			}
		} break;
		case EMBED_CUSTOM_PROPERTY: {
			LangRange file;
			if (t.begins_with("--") && t.length() > 2 && t.find_char(' ') < 0 && str.map_range(LangRange(0, t.length()), file)) {
				r_symbols.push_back(make_symbol(SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, t, file, p_use.call));
			}
		} break;
		case EMBED_VARIABLE_EXPRESSION: {
			int i = 0;
			while (i + 2 < t.length()) {
				if (t[i] == '-' && t[i + 1] == '-' && (i == 0 || !is_name_char(t[i - 1]))) {
					int j = i + 2;
					while (j < t.length() && is_name_char(t[j])) {
						j++;
					}
					LangRange file;
					if (j > i + 2 && str.map_range(LangRange(i, j), file)) {
						r_symbols.push_back(make_symbol(SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, t.substr(i, j - i), file, p_use.call));
					}
					i = j;
				} else {
					i++;
				}
			}
		} break;
		case EMBED_COMPONENT_TAG: {
			LangRange file;
			bool valid = t.find_char('-') > 0;
			for (int i = 0; i < t.length() && valid; i++) {
				valid = (t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '-' || t[i] == '_' || t[i] == '.';
			}
			if (valid && str.map_range(LangRange(0, t.length()), file)) {
				r_symbols.push_back(make_symbol(SYMBOL_COMPONENT, ROLE_USAGE, t.to_lower(), file, p_use.call));
			}
		} break;
		case EMBED_PATH: {
			LangRange file;
			if (str.map_range(LangRange(0, t.length()), file)) {
				r_symbols.push_back(make_symbol(SYMBOL_PATH, ROLE_USAGE, t, file, p_use.call));
			}
		} break;
		case EMBED_SELECTOR:
		case EMBED_HTML:
		case EMBED_CSS: {
			// The text goes through the same analysis as a file of that language: no second selector or markup reader.
			const bool selector = p_use.kind == EMBED_SELECTOR;
			const Ref<LangDocument> doc = LangDocument::analyse(p_use.kind == EMBED_HTML ? "embedded.html" : "embedded.css", selector ? t + "{}" : t);
			for (const LangSymbol &s : doc->get_symbols()) {
				bool keep = false;
				switch (s.kind) {
					case SYMBOL_CLASS:
					case SYMBOL_ID:
					case SYMBOL_COMPONENT:
						keep = true;
						break;
					case SYMBOL_CUSTOM_PROPERTY:
					case SYMBOL_KEYFRAMES:
					case SYMBOL_FONT_FAMILY:
						keep = !selector;
						break;
					default:
						break;
				}
				LangRange file;
				if (!keep || s.range.end > t.length() || !str.map_range(s.range, file)) {
					continue;
				}
				// A selector in a string asks for elements: it uses the classes and ids, whatever the parser calls a selector in a rule.
				r_symbols.push_back(make_symbol(s.kind, selector ? ROLE_USAGE : s.role, s.name, file, p_use.call));
				r_symbols.write[r_symbols.size() - 1].detail = selector ? p_use.call : s.detail;
			}
		} break;
	}
}

} // namespace HtmlUI
