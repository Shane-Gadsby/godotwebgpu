/**************************************************************************/
/*  presentational_hints.cpp                                              */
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

#include "presentational_hints.h"

#include "css_values.h"

// HTML Rendering section, "Presentational hints" (15.3 to 15.5), checked against Chrome's computed styles. Every value is
// rebuilt from parsed numbers or escaped text, so no attribute can add a declaration of its own.

namespace HtmlUI {

namespace {

enum HintTag : uint8_t {
	HT_NONE,
	HT_BODY,
	HT_TABLE,
	HT_SECTION, // thead, tbody, tfoot
	HT_ROW,
	HT_CELL,
	HT_COL, // col, colgroup
	HT_CAPTION,
	HT_BLOCK_ALIGN, // div, p
	HT_HEADING,
	HT_IMG,
	HT_HR,
	HT_FONT,
	HT_A,
	HT_BR,
	HT_OL,
	HT_UL,
	HT_LI,
};

HintTag hint_tag(const StringName &p_tag) {
	static HashMap<StringName, uint8_t> tags;
	if (tags.is_empty()) {
		const struct {
			const char *name;
			HintTag tag;
		} list[] = {
			{ "body", HT_BODY },
			{ "table", HT_TABLE },
			{ "thead", HT_SECTION },
			{ "tbody", HT_SECTION },
			{ "tfoot", HT_SECTION },
			{ "tr", HT_ROW },
			{ "td", HT_CELL },
			{ "th", HT_CELL },
			{ "col", HT_COL },
			{ "colgroup", HT_COL },
			{ "caption", HT_CAPTION },
			{ "div", HT_BLOCK_ALIGN },
			{ "p", HT_BLOCK_ALIGN },
			{ "h1", HT_HEADING },
			{ "h2", HT_HEADING },
			{ "h3", HT_HEADING },
			{ "h4", HT_HEADING },
			{ "h5", HT_HEADING },
			{ "h6", HT_HEADING },
			{ "img", HT_IMG },
			{ "hr", HT_HR },
			{ "font", HT_FONT },
			{ "a", HT_A },
			{ "br", HT_BR },
			{ "ol", HT_OL },
			{ "ul", HT_UL },
			{ "li", HT_LI },
		};
		for (const auto &e : list) {
			tags[StringName(e.name)] = e.tag;
		}
	}
	const uint8_t *t = tags.getptr(p_tag);
	return t ? (HintTag)*t : HT_NONE;
}

_FORCE_INLINE_ bool is_html_ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\f' || p_c == '\r';
}

_FORCE_INLINE_ bool is_digit(char32_t p_c) {
	return p_c >= '0' && p_c <= '9';
}

String trim_ws(const String &p_s) {
	int b = 0, e = p_s.length();
	while (b < e && is_html_ws(p_s[b])) {
		b++;
	}
	while (e > b && is_html_ws(p_s[e - 1])) {
		e--;
	}
	return p_s.substr(b, e - b);
}

const String *attr_value(const Node &p_node, const char *p_name) {
	for (const Attribute &a : p_node.attributes) {
		if (a.name == p_name) {
			return &a.value;
		}
	}
	return nullptr;
}

// ---- Value parsers ----

// HTML "rules for parsing dimension values": leading white space, a number that starts with a digit, then `%` for a
// percentage and anything else (even trailing text) for pixels.
bool parse_dimension(const String &p_in, double &r_value, bool &r_percent) {
	const int n = p_in.length();
	int i = 0;
	while (i < n && is_html_ws(p_in[i])) {
		i++;
	}
	if (i >= n || !is_digit(p_in[i])) {
		return false;
	}
	double v = 0.0;
	while (i < n && is_digit(p_in[i])) {
		v = v * 10.0 + (p_in[i] - '0');
		i++;
		if (v > 1e9) {
			return false;
		}
	}
	if (i + 1 < n && p_in[i] == '.' && is_digit(p_in[i + 1])) {
		i++;
		double scale = 0.1;
		while (i < n && is_digit(p_in[i])) {
			v += (p_in[i] - '0') * scale;
			scale *= 0.1;
			i++;
		}
	}
	r_value = v;
	r_percent = i < n && p_in[i] == '%';
	return true;
}

// "2.5" or "50%" as CSS.
String dimension_css(double p_value, bool p_percent) {
	return String::num(p_value, 4) + (p_percent ? "%" : "px");
}

bool dimension_text(const String &p_in, String &r_css) {
	double v = 0.0;
	bool pct = false;
	if (!parse_dimension(p_in, v, pct)) {
		return false;
	}
	r_css = dimension_css(v, pct);
	return true;
}

// The integer a string starts with after white space and an optional sign (Blink's String::ToInt); 0 without one.
int to_int(const String &p_in) {
	const int n = p_in.length();
	int i = 0;
	while (i < n && is_html_ws(p_in[i])) {
		i++;
	}
	bool neg = false;
	if (i < n && (p_in[i] == '-' || p_in[i] == '+')) {
		neg = p_in[i] == '-';
		i++;
	}
	int64_t v = 0;
	while (i < n && is_digit(p_in[i])) {
		v = v * 10 + (p_in[i] - '0');
		i++;
		if (v > 100000000) {
			v = 100000000;
		}
	}
	return (int)(neg ? -v : v);
}

int hex_value(char32_t p_c) {
	if (p_c >= '0' && p_c <= '9') {
		return p_c - '0';
	}
	if (p_c >= 'a' && p_c <= 'f') {
		return p_c - 'a' + 10;
	}
	if (p_c >= 'A' && p_c <= 'F') {
		return p_c - 'A' + 10;
	}
	return -1;
}

// HTML "rules for parsing a legacy colour value". Returns "rgb(r, g, b)", or an empty string for the cases that fail.
String legacy_color(const String &p_in) {
	String s = trim_ws(p_in);
	if (s.is_empty() || s.to_lower() == "transparent") {
		return String();
	}
	Color named;
	if (css_named_color(s, named)) {
		return vformat("rgb(%d, %d, %d)", (int)Math::round(named.r * 255.0f), (int)Math::round(named.g * 255.0f), (int)Math::round(named.b * 255.0f));
	}
	if (s.length() == 4 && s[0] == '#' && hex_value(s[1]) >= 0 && hex_value(s[2]) >= 0 && hex_value(s[3]) >= 0) {
		return vformat("rgb(%d, %d, %d)", hex_value(s[1]) * 17, hex_value(s[2]) * 17, hex_value(s[3]) * 17);
	}
	LocalVector<int> digits;
	for (int i = 0; i < s.length() && digits.size() < 128; i++) {
		const char32_t c = s[i];
		if (c > 0xFFFF) {
			digits.push_back(0);
			if (digits.size() < 128) {
				digits.push_back(0);
			}
		} else {
			digits.push_back(c);
		}
	}
	if (digits.size() > 0 && digits[0] == '#') {
		digits.remove_at(0);
	}
	for (uint32_t i = 0; i < digits.size(); i++) {
		const int h = hex_value((char32_t)digits[i]);
		digits[i] = h < 0 ? 0 : h;
	}
	while (digits.is_empty() || digits.size() % 3 != 0) {
		digits.push_back(0);
	}
	int len = digits.size() / 3;
	int comp[3][128];
	for (int c = 0; c < 3; c++) {
		for (int i = 0; i < len; i++) {
			comp[c][i] = digits[c * len + i];
		}
	}
	int first = 0;
	if (len > 8) {
		first = len - 8;
		len = 8;
	}
	while (len > 2 && comp[0][first] == 0 && comp[1][first] == 0 && comp[2][first] == 0) {
		first++;
		len--;
	}
	if (len > 2) {
		len = 2;
	}
	int rgb[3] = {};
	for (int c = 0; c < 3; c++) {
		int v = 0;
		for (int i = 0; i < len; i++) {
			v = v * 16 + comp[c][first + i];
		}
		rgb[c] = v;
	}
	return vformat("rgb(%d, %d, %d)", rgb[0], rgb[1], rgb[2]);
}

String quoted(const String &p_text) {
	String out = "\"";
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\\') {
			out += String::chr('\\');
			out += String::chr(c);
		} else if (c < 0x20) {
			out += " ";
		} else {
			out += String::chr(c);
		}
	}
	return out + "\"";
}

bool ieq(const String &p_a, const char *p_b) {
	return css_ascii_eq(p_a, p_b);
}

// ---- Declaration builder ----

struct Out {
	String css;
	void add(const char *p_prop, const String &p_value) {
		css += p_prop;
		css += ": ";
		css += p_value;
		css += "; ";
	}
	void add_color(const char *p_prop, const String &p_attr) {
		String c = legacy_color(p_attr);
		if (!c.is_empty()) {
			add(p_prop, c);
		}
	}
	void add_length(const char *p_prop, const String &p_attr) {
		String l;
		if (dimension_text(p_attr, l)) {
			add(p_prop, l);
		}
	}
	void add_background(const String &p_attr) {
		String u = trim_ws(p_attr);
		if (!u.is_empty()) {
			add("background-image", "url(" + quoted(u) + ")");
		}
	}
};

// text-align from an `align` attribute on a table part or cell: the -webkit- forms are what Chrome computes.
void add_part_align(Out &o, const String &p_value) {
	if (ieq(p_value, "center") || ieq(p_value, "middle")) {
		o.add("text-align", "-webkit-center");
	} else if (ieq(p_value, "left")) {
		o.add("text-align", "-webkit-left");
	} else if (ieq(p_value, "right")) {
		o.add("text-align", "-webkit-right");
	} else if (ieq(p_value, "justify")) {
		o.add("text-align", "justify");
	}
}

void add_valign(Out &o, const String &p_value) {
	if (ieq(p_value, "top") || ieq(p_value, "middle") || ieq(p_value, "bottom") || ieq(p_value, "baseline")) {
		o.add("vertical-align", p_value.to_lower());
	}
}

// A body margin attribute: an integer of at least zero, taken from the digits it starts with ("10%" and "3em" are 10 and 3, "-5",
// "abc" and an overflowing number give none).
bool body_margin_value(const String *p_attr, int &r_value) {
	if (!p_attr) {
		return false;
	}
	const int n = p_attr->length();
	int i = 0;
	while (i < n && is_html_ws((*p_attr)[i])) {
		i++;
	}
	if (i < n && (*p_attr)[i] == '+') {
		i++;
	}
	if (i >= n || !is_digit((*p_attr)[i])) {
		return false;
	}
	int64_t v = 0;
	while (i < n && is_digit((*p_attr)[i])) {
		v = v * 10 + ((*p_attr)[i] - '0');
		i++;
		if (v > INT32_MAX) {
			return false;
		}
	}
	r_value = (int)v;
	return true;
}

enum TableRules : uint8_t {
	RULES_UNSET,
	RULES_NONE,
	RULES_GROUPS,
	RULES_ROWS,
	RULES_COLS,
	RULES_ALL,
};

// The `rules` attribute as Blink reads it: one of five keywords, case-insensitively and untrimmed; anything else is as if it was absent.
TableRules table_rules(const Node &p_table) {
	const String *rules = attr_value(p_table, "rules");
	if (!rules) {
		return RULES_UNSET;
	}
	if (ieq(*rules, "none")) {
		return RULES_NONE;
	} else if (ieq(*rules, "groups")) {
		return RULES_GROUPS;
	} else if (ieq(*rules, "rows")) {
		return RULES_ROWS;
	} else if (ieq(*rules, "cols")) {
		return RULES_COLS;
	} else if (ieq(*rules, "all")) {
		return RULES_ALL;
	}
	return RULES_UNSET;
}

// Blink's ParseBorderWidthAttribute: a non-negative integer, 1 for an empty value or one that is not a number.
int table_border_width(const String &p_value) {
	const String t = trim_ws(p_value);
	return (!t.is_empty() && is_digit(t[0])) ? to_int(t) : 1;
}

// The `bordercolor` attribute counts when it is not empty, even when it gives no colour (Blink's border_color_attr_).
bool table_has_border_color(const Node &p_table) {
	const String *bc = attr_value(p_table, "bordercolor");
	return bc && !bc->is_empty();
}

// What a table's border, cellpadding, rules and bordercolor attributes give each of its cells (Blink's GetCellBorders()):
// `rules` decides when it is one of its five words, else a border greater than zero gives inset cells, solid with a bordercolor.
void add_cell_hints_from_table(Out &o, const Node &p_table) {
	if (const String *cp = attr_value(p_table, "cellpadding")) {
		o.add("padding", itos(MAX(0, to_int(*cp))) + "px");
	}
	const TableRules rules = table_rules(p_table);
	const String *border = attr_value(p_table, "border");
	const bool border_attr = border && table_border_width(*border) > 0;
	if (rules == RULES_NONE || rules == RULES_GROUPS) {
		return;
	}
	if (rules == RULES_ALL) {
		o.add("border-width", "1px");
		o.add("border-style", "solid");
		o.add("border-color", "inherit");
	} else if (rules == RULES_COLS) {
		o.add("border-left-width", "1px");
		o.add("border-right-width", "1px");
		o.add("border-left-style", "solid");
		o.add("border-right-style", "solid");
		o.add("border-color", "inherit");
	} else if (rules == RULES_ROWS) {
		o.add("border-top-width", "1px");
		o.add("border-bottom-width", "1px");
		o.add("border-top-style", "solid");
		o.add("border-bottom-style", "solid");
		o.add("border-color", "inherit");
	} else if (border_attr) {
		o.add("border-width", "1px");
		o.add("border-style", table_has_border_color(p_table) ? "solid" : "inset");
		o.add("border-color", "inherit");
	}
}

// The table's own border from `border`, `frame`, `bordercolor` and `rules` (HTMLTableElement in Blink). Declared after the other
// hints, so each property's last declaration is the one the cascade reads.
void add_table_border_hints(Out &o, const Node &p_table) {
	if (table_rules(p_table) != RULES_UNSET) {
		// Any of the five `rules` values gives the table the collapsing border model and a hidden border of its own (Blink's
		// html.css), which a `border` or `frame` below still replaces.
		o.add("border-collapse", "collapse");
		o.add("border-style", "hidden");
	}
	const String *border = attr_value(p_table, "border");
	const int border_width = border ? table_border_width(*border) : -1;
	if (border) {
		o.add("border-width", itos(border_width) + "px");
	}
	if (const String *bc = attr_value(p_table, "bordercolor")) {
		if (!bc->is_empty()) {
			o.add_color("border-color", *bc);
		}
	}
	// `frame` names the sides that keep the border; the others are hidden. Case-insensitive, and not trimmed.
	const String *frame = attr_value(p_table, "frame");
	bool top = false, right = false, bottom = false, left = false, valid = false;
	if (frame) {
		valid = true;
		if (ieq(*frame, "void")) {
			// Every side hidden.
		} else if (ieq(*frame, "above")) {
			top = true;
		} else if (ieq(*frame, "below")) {
			bottom = true;
		} else if (ieq(*frame, "hsides")) {
			top = bottom = true;
		} else if (ieq(*frame, "lhs")) {
			left = true;
		} else if (ieq(*frame, "rhs")) {
			right = true;
		} else if (ieq(*frame, "vsides")) {
			left = right = true;
		} else if (ieq(*frame, "box") || ieq(*frame, "border")) {
			top = right = bottom = left = true;
		} else {
			valid = false;
		}
	}
	if (valid) {
		if (!border) {
			o.add("border-width", "1px");
		}
		o.add("border-top-style", top ? "solid" : "hidden");
		o.add("border-right-style", right ? "solid" : "hidden");
		o.add("border-bottom-style", bottom ? "solid" : "hidden");
		o.add("border-left-style", left ? "solid" : "hidden");
	} else if (border_width > 0) {
		o.add("border-style", table_has_border_color(p_table) ? "solid" : "outset");
	}
}

String legacy_font_size(const String &p_in) {
	const int n = p_in.length();
	int i = 0;
	while (i < n && is_html_ws(p_in[i])) {
		i++;
	}
	if (i >= n) {
		return String();
	}
	char32_t sign = 0;
	if (p_in[i] == '+' || p_in[i] == '-') {
		sign = p_in[i];
		i++;
	}
	if (i >= n || !is_digit(p_in[i])) {
		return String();
	}
	int64_t v = 0;
	while (i < n && is_digit(p_in[i])) {
		v = MIN<int64_t>(v * 10 + (p_in[i] - '0'), 1000);
		i++;
	}
	int64_t size = sign == '+' ? 3 + v : (sign == '-' ? 3 - v : v);
	size = CLAMP<int64_t>(size, 1, 7);
	static const char *names[] = { "x-small", "small", "medium", "large", "x-large", "xx-large", "xxx-large" };
	return names[size - 1];
}

// A font face list: each name quoted, except the generic families.
String font_family_list(const String &p_in) {
	String out;
	for (const String &part : p_in.split(",", false)) {
		const String name = trim_ws(part);
		if (name.is_empty()) {
			continue;
		}
		if (!out.is_empty()) {
			out += ", ";
		}
		if (ieq(name, "serif") || ieq(name, "sans-serif") || ieq(name, "monospace") || ieq(name, "cursive") || ieq(name, "fantasy") || ieq(name, "system-ui")) {
			out += name.to_lower();
		} else {
			out += quoted(name);
		}
	}
	return out;
}

String list_style_for_type(const String &p_value, bool p_ordered_markers, bool p_bullets) {
	if (p_ordered_markers) {
		if (p_value == "1") {
			return "decimal";
		} else if (p_value == "a") {
			return "lower-alpha";
		} else if (p_value == "A") {
			return "upper-alpha";
		} else if (p_value == "i") {
			return "lower-roman";
		} else if (p_value == "I") {
			return "upper-roman";
		}
	}
	if (p_bullets) {
		if (ieq(p_value, "disc")) {
			return "disc";
		} else if (ieq(p_value, "circle")) {
			return "circle";
		} else if (ieq(p_value, "square")) {
			return "square";
		}
	}
	return String();
}

static thread_local uint64_t g_ancestor_steps = 0;

// The nearest ancestor with a tag, or INVALID_NODE.
NodeId ancestor_with_tag(const Dom &p_dom, NodeId p_node, const StringName &p_tag) {
	for (NodeId p = p_dom.get(p_node).parent; p != INVALID_NODE; p = p_dom.get(p).parent) {
		g_ancestor_steps++;
		if (p_dom.get(p).type == NODE_ELEMENT && p_dom.get(p).tag == p_tag) {
			return p;
		}
	}
	return INVALID_NODE;
}

} // namespace

uint64_t css_presentational_hint_ancestor_steps() {
	return g_ancestor_steps;
}

String css_presentational_hints(const Dom &p_dom, NodeId p_node) {
	const Node &node = p_dom.get(p_node);
	if (node.type != NODE_ELEMENT) {
		return String();
	}
	const HintTag tag = hint_tag(node.tag);
	if (tag == HT_NONE) {
		// SVG presentation attributes on <svg> and what is inside it: fill, stroke and stroke-width are CSS properties here.
		static const StringName svg_tag("svg");
		if (node.attributes.is_empty()) {
			return String();
		}
		Out svg;
		for (const Attribute &a : node.attributes) {
			if (a.name == "color" || a.name == "fill" || a.name == "stroke" || a.name == "stroke-width" || a.name == "fill-opacity" || a.name == "stroke-opacity" || a.name == "stroke-linecap" || a.name == "stroke-linejoin" || a.name == "stroke-miterlimit" || a.name == "stroke-dasharray" || a.name == "stroke-dashoffset" || a.name == "fill-rule" || a.name == "clip-rule") {
				svg.css += String(a.name) + ": " + a.value + "; ";
			} else if (node.tag == svg_tag && (a.name == "width" || a.name == "height")) {
				// The size of an <svg> element is a presentation attribute too: `width="20"` is `width: 20px` to the cascade, so a
				// CSS width beside a height attribute leaves the height alone. A bare number is px; a length keeps its unit.
				const String v = trim_ws(a.value);
				static const char *units[] = { "px", "pt", "pc", "mm", "cm", "in", "em", "ex", "%", nullptr };
				String number = v;
				String unit;
				for (int u = 0; units[u]; u++) {
					if (v.to_lower().ends_with(units[u])) {
						unit = units[u];
						number = v.substr(0, v.length() - unit.length());
						break;
					}
				}
				if (number.is_valid_float() && number.to_float() >= 0.0f) {
					svg.css += String(a.name) + ": " + number + (unit.is_empty() ? String("px") : unit) + "; ";
				}
			}
		}
		if (svg.css.is_empty() || (node.tag != svg_tag && ancestor_with_tag(p_dom, p_node, svg_tag) == INVALID_NODE)) {
			return String(); // (only an element with an attribute an <svg> reads is looked at for one above it)
		}
		return svg.css;
	}
	Out o;
	if (tag == HT_SECTION || tag == HT_ROW) {
		// The cells' border colour is `inherit` (the table's, as Blink has it), which the cell would read from its row: the row
		// section and row carry the table's colour down when the table asks for borders, so a colour the table has comes through.
		static const StringName table_tag("table");
		const NodeId table = ancestor_with_tag(p_dom, p_node, table_tag);
		if (table != INVALID_NODE) {
			const Node &tn = p_dom.get(table);
			if (attr_value(tn, "border") || attr_value(tn, "rules") || attr_value(tn, "bordercolor")) {
				o.add("border-color", "inherit");
			}
		}
	}
	if (tag == HT_CELL) {
		static const StringName table_tag("table");
		const NodeId table = ancestor_with_tag(p_dom, p_node, table_tag);
		if (table != INVALID_NODE) {
			add_cell_hints_from_table(o, p_dom.get(table));
		}
	}
	for (const Attribute &a : node.attributes) {
		const StringName &n = a.name;
		const String &v = a.value;
		switch (tag) {
			case HT_BODY:
				if (n == "bgcolor") {
					o.add_color("background-color", v);
				} else if (n == "background") {
					o.add_background(v);
				} else if (n == "text") {
					o.add_color("color", v);
				} else if (n == "marginwidth" || n == "leftmargin" || n == "marginheight" || n == "topmargin") {
					// Each one that holds a number sets both margins of its axis, so the last in the document wins (rightmargin and
					// bottommargin do nothing).
					int px = 0;
					if (body_margin_value(&v, px)) {
						const bool horizontal = n == "marginwidth" || n == "leftmargin";
						o.add(horizontal ? "margin-left" : "margin-top", itos(px) + "px");
						o.add(horizontal ? "margin-right" : "margin-bottom", itos(px) + "px");
					}
				}
				break;
			case HT_TABLE:
				if (n == "bgcolor") {
					o.add_color("background-color", v);
				} else if (n == "background") {
					o.add_background(v);
				} else if (n == "cellspacing") {
					double d = 0.0;
					bool pct = false;
					if (parse_dimension(v, d, pct)) {
						o.add("border-spacing", String::num(d, 4) + "px");
					}
				} else if (n == "width") {
					o.add_length("width", v);
				} else if (n == "height") {
					o.add_length("height", v);
				} else if (n == "align") {
					if (ieq(v, "left")) {
						o.add("float", "left");
					} else if (ieq(v, "right")) {
						o.add("float", "right");
					} else if (ieq(v, "center")) {
						o.add("margin-left", "auto");
						o.add("margin-right", "auto");
					}
				}
				break;
			case HT_SECTION:
			case HT_ROW:
				if (n == "bgcolor") {
					o.add_color("background-color", v);
				} else if (n == "background") {
					o.add_background(v);
				} else if (n == "align") {
					add_part_align(o, v);
				} else if (n == "valign") {
					add_valign(o, v);
				} else if (n == "height") {
					o.add_length("height", v);
				}
				break;
			case HT_CELL:
				if (n == "bgcolor") {
					o.add_color("background-color", v);
				} else if (n == "background") {
					o.add_background(v);
				} else if (n == "align") {
					add_part_align(o, v);
				} else if (n == "valign") {
					add_valign(o, v);
				} else if (n == "width" || n == "height") {
					// A zero is ignored (Blink: `width="0"` on a cell changes nothing).
					if (to_int(v) > 0) {
						o.add_length(n == "width" ? "width" : "height", v);
					}
				} else if (n == "nowrap") {
					o.add("white-space", "nowrap");
				}
				break;
			case HT_COL:
				if (n == "width") {
					o.add_length("width", v);
				}
				break;
			case HT_CAPTION:
				if (n == "align") {
					if (ieq(v, "top")) {
						o.add("caption-side", "top");
					} else if (ieq(v, "bottom")) {
						o.add("caption-side", "bottom");
					}
				}
				break;
			case HT_BLOCK_ALIGN:
				if (n == "align") {
					if (ieq(v, "center") || ieq(v, "middle")) {
						o.add("text-align", "-webkit-center");
					} else if (ieq(v, "left")) {
						o.add("text-align", "-webkit-left");
					} else if (ieq(v, "right")) {
						o.add("text-align", "-webkit-right");
					} else if (ieq(v, "justify")) {
						o.add("text-align", "justify");
					}
				}
				break;
			case HT_HEADING:
				if (n == "align") {
					if (ieq(v, "center") || ieq(v, "left") || ieq(v, "right") || ieq(v, "justify")) {
						o.add("text-align", v.to_lower());
					}
				}
				break;
			case HT_IMG:
				if (n == "width") {
					o.add_length("width", v);
				} else if (n == "height") {
					o.add_length("height", v);
				} else if (n == "border") {
					o.add("border-width", itos(MAX(0, to_int(v))) + "px");
					o.add("border-style", "solid");
				} else if (n == "hspace") {
					String l;
					if (dimension_text(v, l)) {
						o.add("margin-left", l);
						o.add("margin-right", l);
					}
				} else if (n == "vspace") {
					String l;
					if (dimension_text(v, l)) {
						o.add("margin-top", l);
						o.add("margin-bottom", l);
					}
				} else if (n == "align") {
					if (ieq(v, "left")) {
						o.add("float", "left");
						o.add("vertical-align", "top");
					} else if (ieq(v, "right")) {
						o.add("float", "right");
						o.add("vertical-align", "top");
					} else if (ieq(v, "top")) {
						o.add("vertical-align", "top");
					} else if (ieq(v, "middle") || ieq(v, "center")) {
						o.add("vertical-align", "-webkit-baseline-middle");
					} else if (ieq(v, "absmiddle")) {
						o.add("vertical-align", "middle");
					} else if (ieq(v, "bottom") || ieq(v, "baseline")) {
						o.add("vertical-align", "baseline");
					} else if (ieq(v, "absbottom")) {
						o.add("vertical-align", "bottom");
					} else if (ieq(v, "texttop")) {
						o.add("vertical-align", "text-top");
					}
				}
				break;
			case HT_HR:
				if (n == "align") {
					if (ieq(v, "left")) {
						o.add("margin-left", "0");
						o.add("margin-right", "auto");
					} else if (ieq(v, "right")) {
						o.add("margin-left", "auto");
						o.add("margin-right", "0");
					} else {
						o.add("margin-left", "auto");
						o.add("margin-right", "auto");
					}
				} else if (n == "width") {
					o.add_length("width", v);
				} else if (n == "color") {
					String c = legacy_color(v);
					if (!c.is_empty()) {
						o.add("border-style", "solid");
						o.add("border-color", c);
						o.add("background-color", c);
					}
				} else if (n == "noshade") {
					if (!attr_value(node, "color")) {
						o.add("border-style", "solid");
						o.add("border-color", "rgb(128, 128, 128)");
						o.add("background-color", "rgb(128, 128, 128)");
					}
				} else if (n == "size") {
					const int size = to_int(v);
					if (size <= 1) {
						o.add("border-bottom-width", "0");
					} else {
						o.add("height", itos(size - 2) + "px");
					}
				}
				break;
			case HT_FONT:
				if (n == "color") {
					o.add_color("color", v);
				} else if (n == "size") {
					String s = legacy_font_size(v);
					if (!s.is_empty()) {
						o.add("font-size", s);
					}
				} else if (n == "face") {
					String f = font_family_list(v);
					if (!f.is_empty()) {
						o.add("font-family", f);
					}
				}
				break;
			case HT_BR:
				if (n == "clear") {
					if (ieq(v, "left")) {
						o.add("clear", "left");
					} else if (ieq(v, "right")) {
						o.add("clear", "right");
					} else if (ieq(v, "all") || ieq(v, "both")) {
						o.add("clear", "both");
					}
				}
				break;
			case HT_OL:
				if (n == "type") {
					String t = list_style_for_type(v, true, false);
					if (!t.is_empty()) {
						o.add("list-style-type", t);
					}
				}
				break;
			case HT_UL:
				if (n == "type") {
					String t = list_style_for_type(v, false, true);
					if (!t.is_empty()) {
						o.add("list-style-type", t);
					}
				}
				break;
			case HT_LI:
				if (n == "type") {
					String t = list_style_for_type(v, true, true);
					if (!t.is_empty()) {
						o.add("list-style-type", t);
					}
				}
				break;
			default:
				break;
		}
	}
	if (tag == HT_TABLE) {
		add_table_border_hints(o, node);
	}
	if (tag == HT_IMG) {
		// width and height together also give the aspect ratio, which a stylesheet that sets one of them keeps (Blink).
		const String *w = attr_value(node, "width");
		const String *h = attr_value(node, "height");
		double wv, hv;
		bool wp, hp;
		if (w && h && parse_dimension(*w, wv, wp) && parse_dimension(*h, hv, hp) && !wp && !hp && wv > 0 && hv > 0) {
			o.add("aspect-ratio", "auto " + String::num(wv, 4) + " / " + String::num(hv, 4));
		}
	}
	return o.css;
}

bool css_legacy_color(const String &p_value, Color &r_color) {
	const String c = legacy_color(p_value);
	if (!c.begins_with("rgb(")) {
		return false;
	}
	const Vector<String> parts = c.substr(4, c.length() - 5).split(",");
	if (parts.size() != 3) {
		return false;
	}
	r_color = Color(parts[0].strip_edges().to_int() / 255.0f, parts[1].strip_edges().to_int() / 255.0f, parts[2].strip_edges().to_int() / 255.0f, 1.0f);
	return true;
}

Color css_document_link_color(const Dom *p_dom, int p_kind) {
	static const Color defaults[3] = { Color::hex(0x0000eeff), Color::hex(0x551a8bff), Color::hex(0xff0000ff) };
	static const char *const names[3] = { "link", "vlink", "alink" };
	ERR_FAIL_INDEX_V(p_kind, 3, Color());
	if (p_dom) {
		const NodeId body = p_dom->get_body();
		if (body != INVALID_NODE) {
			const String *v = attr_value(p_dom->get(body), names[p_kind]);
			Color c;
			if (v && css_legacy_color(*v, c)) {
				return c;
			}
		}
	}
	return defaults[p_kind];
}

bool css_presentational_hint_reaches_descendants(const StringName &p_attribute) {
	static const StringName border("border"), cellpadding("cellpadding"), rules("rules"), bordercolor("bordercolor"), link("link"), vlink("vlink"), alink("alink");
	return p_attribute == border || p_attribute == cellpadding || p_attribute == rules || p_attribute == bordercolor || p_attribute == link || p_attribute == vlink || p_attribute == alink;
}

} // namespace HtmlUI
