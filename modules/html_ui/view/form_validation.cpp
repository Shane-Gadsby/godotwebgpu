/**************************************************************************/
/*  form_validation.cpp                                                   */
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

// Constraint validation (HTML Standard 4.10.15): the validity of a control, the states :valid :invalid :user-invalid
// :in-range :out-of-range follow from it, checkValidity() / reportValidity() / setCustomValidity(), a form that is not submitted
// while a control is invalid, and the message bubble that says why. Also form reset.

#include "form_controls.h"
#include "html_view.h"

#include "core/os/os.h"
#include "core/os/spin_lock.h"

namespace HtmlUI {

namespace {

// ---------------------------------------------------------------------------------------------------------------------
// A small regular expression engine for `pattern`: the JavaScript syntax the attribute uses, for the whole value. Literals, `.`,
// classes (with ranges, negation and \d \w \s), groups (capturing and not), alternation, `* + ? {n,m}` (greedy and lazy) and ^ $.
// A pattern it cannot read is no constraint, as for a browser that cannot compile it.

struct RxItem;

struct RxSeq {
	Vector<RxItem> items;
};

struct RxItem {
	enum Kind {
		CHAR,
		ANY,
		CLASS,
		GROUP,
		BOL,
		EOL,
	};
	Kind kind = CHAR;
	char32_t ch = 0;
	Vector<Vector2i> ranges; // CLASS: inclusive code point ranges.
	bool negate = false;
	Vector<RxSeq> alts; // GROUP
	int min = 1;
	int max = 1;
	bool greedy = true;
};

class RxParser {
	const String &p;
	int i = 0;
	bool failed = false;
	int depth = 0;

	bool at_end() const { return i >= p.length(); }

	static void add_class_escape(char32_t p_c, Vector<Vector2i> &r_ranges, bool &r_negate_all) {
		switch (p_c) {
			case 'd':
				r_ranges.push_back(Vector2i('0', '9'));
				break;
			case 'w':
				r_ranges.push_back(Vector2i('a', 'z'));
				r_ranges.push_back(Vector2i('A', 'Z'));
				r_ranges.push_back(Vector2i('0', '9'));
				r_ranges.push_back(Vector2i('_', '_'));
				break;
			case 's':
				r_ranges.push_back(Vector2i(' ', ' '));
				r_ranges.push_back(Vector2i('\t', '\r'));
				r_ranges.push_back(Vector2i(0xA0, 0xA0));
				break;
			default:
				break;
		}
		r_negate_all = false;
	}

	static char32_t literal_escape(char32_t p_c) {
		switch (p_c) {
			case 'n':
				return '\n';
			case 't':
				return '\t';
			case 'r':
				return '\r';
			case 'f':
				return '\f';
			case 'v':
				return '\v';
			case '0':
				return 0;
			default:
				return p_c;
		}
	}

	RxItem parse_class() {
		RxItem it;
		it.kind = RxItem::CLASS;
		if (!at_end() && p[i] == '^') {
			it.negate = true;
			i++;
		}
		bool first = true;
		while (!at_end() && (p[i] != ']' || first)) {
			first = false;
			char32_t lo = p[i++];
			if (lo == '\\' && !at_end()) {
				const char32_t e = p[i++];
				if (e == 'd' || e == 'w' || e == 's') {
					bool unused = false;
					add_class_escape(e, it.ranges, unused);
					continue;
				}
				if (e == 'D' || e == 'W' || e == 'S') {
					// A negated class inside a class: the complement, as ranges.
					Vector<Vector2i> pos;
					bool unused = false;
					add_class_escape(e + 32, pos, unused);
					char32_t next = 0;
					for (const Vector2i &r : pos) {
						if ((char32_t)r.x > next) {
							it.ranges.push_back(Vector2i(next, r.x - 1));
						}
						next = r.y + 1;
					}
					it.ranges.push_back(Vector2i(next, 0x10FFFF));
					continue;
				}
				lo = literal_escape(e);
			}
			char32_t hi = lo;
			if (i + 1 < p.length() && p[i] == '-' && p[i + 1] != ']') {
				i++;
				hi = p[i++];
				if (hi == '\\' && !at_end()) {
					hi = literal_escape(p[i++]);
				}
				if (hi < lo) {
					failed = true;
				}
			}
			it.ranges.push_back(Vector2i(lo, hi));
		}
		if (at_end()) {
			failed = true;
		} else {
			i++; // ]
		}
		return it;
	}

	void parse_quantifier(RxItem &r_item) {
		if (at_end()) {
			return;
		}
		const char32_t c = p[i];
		if (c == '*') {
			r_item.min = 0;
			r_item.max = INT32_MAX;
			i++;
		} else if (c == '+') {
			r_item.min = 1;
			r_item.max = INT32_MAX;
			i++;
		} else if (c == '?') {
			r_item.min = 0;
			r_item.max = 1;
			i++;
		} else if (c == '{') {
			int j = i + 1;
			String a, b;
			bool comma = false;
			while (j < p.length() && p[j] != '}') {
				if (p[j] == ',') {
					comma = true;
				} else if (p[j] >= '0' && p[j] <= '9') {
					(comma ? b : a) += String::chr(p[j]);
				} else {
					return; // Not a quantifier: a literal brace.
				}
				j++;
			}
			if (j >= p.length() || a.is_empty()) {
				return;
			}
			r_item.min = a.to_int();
			r_item.max = comma ? (b.is_empty() ? INT32_MAX : b.to_int()) : r_item.min;
			if (r_item.max < r_item.min) {
				failed = true;
			}
			i = j + 1;
		} else {
			return;
		}
		if (!at_end() && p[i] == '?') {
			r_item.greedy = false;
			i++;
		}
	}

	RxSeq parse_seq() {
		RxSeq seq;
		while (!at_end() && p[i] != '|' && p[i] != ')' && !failed) {
			RxItem it;
			const char32_t c = p[i++];
			switch (c) {
				case '.':
					it.kind = RxItem::ANY;
					break;
				case '^':
					it.kind = RxItem::BOL;
					seq.items.push_back(it);
					continue;
				case '$':
					it.kind = RxItem::EOL;
					seq.items.push_back(it);
					continue;
				case '[':
					it = parse_class();
					break;
				case '(': {
					if (++depth > 32) {
						failed = true;
						break;
					}
					if (i + 1 < p.length() && p[i] == '?' && p[i + 1] == ':') {
						i += 2;
					}
					it.kind = RxItem::GROUP;
					it.alts = parse_alts();
					if (at_end() || p[i] != ')') {
						failed = true;
					} else {
						i++;
					}
					depth--;
				} break;
				case '\\': {
					if (at_end()) {
						failed = true;
						break;
					}
					const char32_t e = p[i++];
					if (e == 'd' || e == 'w' || e == 's' || e == 'D' || e == 'W' || e == 'S') {
						it.kind = RxItem::CLASS;
						bool unused = false;
						add_class_escape(e >= 'a' ? e : e + 32, it.ranges, unused);
						it.negate = e < 'a';
					} else {
						it.ch = literal_escape(e);
					}
				} break;
				case '*':
				case '+':
				case '?':
					failed = true; // Nothing to repeat.
					break;
				default:
					it.ch = c;
					break;
			}
			parse_quantifier(it);
			seq.items.push_back(it);
		}
		return seq;
	}

	Vector<RxSeq> parse_alts() {
		Vector<RxSeq> alts;
		alts.push_back(parse_seq());
		while (!at_end() && p[i] == '|' && !failed) {
			i++;
			alts.push_back(parse_seq());
		}
		return alts;
	}

public:
	RxParser(const String &p_pattern) :
			p(p_pattern) {}

	bool parse(Vector<RxSeq> &r_alts) {
		r_alts = parse_alts();
		return !failed && at_end();
	}
};

struct RxCont {
	const RxSeq *seq = nullptr;
	int idx = 0;
	int count = 0; // repeat: how many times the item at idx has matched
	int start = 0; // repeat: where this repetition began (an empty match ends the loop)
	bool repeat = false;
	const RxCont *next = nullptr;
};

class RxMatcher {
	const String &s;
	int steps = 0;

	bool char_matches(const RxItem &p_item, char32_t p_c) const {
		switch (p_item.kind) {
			case RxItem::CHAR:
				return p_item.ch == p_c;
			case RxItem::ANY:
				return p_c != '\n' && p_c != '\r';
			case RxItem::CLASS: {
				bool in = false;
				for (const Vector2i &r : p_item.ranges) {
					if ((int)p_c >= r.x && (int)p_c <= r.y) {
						in = true;
						break;
					}
				}
				return in != p_item.negate;
			}
			default:
				return false;
		}
	}

	bool run(const RxCont *p_k, int p_pos) {
		if (!p_k) {
			return p_pos == s.length();
		}
		if (p_k->repeat) {
			if (p_pos == p_k->start && p_k->count > 0) {
				return false; // A repetition that matched nothing does not go round again.
			}
			return match_item(*p_k->seq, p_k->idx, p_k->count, p_pos, p_k->next);
		}
		return match_seq(*p_k->seq, p_k->idx, p_pos, p_k->next);
	}

	bool match_seq(const RxSeq &p_seq, int p_idx, int p_pos, const RxCont *p_k) {
		if (++steps > 200000) {
			return false; // A pattern that backtracks without end is no match.
		}
		if (p_idx >= p_seq.items.size()) {
			return run(p_k, p_pos);
		}
		const RxItem &it = p_seq.items[p_idx];
		if (it.kind == RxItem::BOL) {
			return p_pos == 0 && match_seq(p_seq, p_idx + 1, p_pos, p_k);
		}
		if (it.kind == RxItem::EOL) {
			return p_pos == s.length() && match_seq(p_seq, p_idx + 1, p_pos, p_k);
		}
		return match_item(p_seq, p_idx, 0, p_pos, p_k);
	}

	bool match_item(const RxSeq &p_seq, int p_idx, int p_count, int p_pos, const RxCont *p_k) {
		const RxItem &it = p_seq.items[p_idx];
		const bool can_stop = p_count >= it.min;
		const bool can_more = p_count < it.max;
		auto more = [&]() {
			if (!can_more) {
				return false;
			}
			if (it.kind == RxItem::GROUP) {
				RxCont c;
				c.seq = &p_seq;
				c.idx = p_idx;
				c.count = p_count + 1;
				c.start = p_pos;
				c.repeat = true;
				c.next = p_k;
				for (const RxSeq &alt : it.alts) {
					if (match_seq(alt, 0, p_pos, &c)) {
						return true;
					}
				}
				return false;
			}
			return p_pos < s.length() && char_matches(it, s[p_pos]) && match_item(p_seq, p_idx, p_count + 1, p_pos + 1, p_k);
		};
		auto stop = [&]() { return can_stop && match_seq(p_seq, p_idx + 1, p_pos, p_k); };
		return it.greedy ? (more() || stop()) : (stop() || more());
	}

public:
	RxMatcher(const String &p_s) :
			s(p_s) {}

	bool full_match(const Vector<RxSeq> &p_alts) {
		for (const RxSeq &alt : p_alts) {
			if (match_seq(alt, 0, 0, nullptr)) {
				return true;
			}
		}
		return false;
	}
};

// Whether p_value matches the whole of p_pattern; true (no constraint) when the pattern cannot be read.
uint64_t g_pattern_parses = 0;
uint64_t g_radio_visits = 0;

// The patterns compiled so far, by their text: a field's pattern is compiled once and not for every key and every blink. A few dozen at
// most (a page has few patterns); the table starts again when it fills.
struct CompiledPattern {
	bool ok = false;
	Vector<RxSeq> alts;
};

bool pattern_matches(const String &p_pattern, const String &p_value) {
	static HashMap<String, CompiledPattern> compiled;
	static SpinLock lock;
	CompiledPattern pattern;
	bool found = false;
	{
		lock.lock();
		if (const CompiledPattern *c = compiled.getptr(p_pattern)) {
			pattern = *c;
			found = true;
		}
		lock.unlock();
	}
	if (!found) {
		g_pattern_parses++;
		RxParser parser(p_pattern);
		pattern.ok = parser.parse(pattern.alts);
		lock.lock();
		if (compiled.size() >= 64) {
			compiled.clear();
		}
		compiled[p_pattern] = pattern;
		lock.unlock();
	}
	if (!pattern.ok) {
		return true;
	}
	RxMatcher m(p_value);
	return m.full_match(pattern.alts);
}

// ---------------------------------------------------------------------------------------------------------------------
// Types

bool is_email(const String &p_value) {
	const int at = p_value.find("@");
	if (at <= 0 || at != p_value.rfind("@") || at == p_value.length() - 1) {
		return false;
	}
	static const String local_ok = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.!#$%&'*+/=?^_`{|}~-";
	for (int i = 0; i < at; i++) {
		if (!local_ok.contains_char(p_value[i])) {
			return false;
		}
	}
	const Vector<String> labels = p_value.substr(at + 1).split(".", true);
	for (const String &l : labels) {
		if (l.is_empty() || l.length() > 63 || l.begins_with("-") || l.ends_with("-")) {
			return false;
		}
		for (int i = 0; i < l.length(); i++) {
			const char32_t c = l[i];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) {
				return false;
			}
		}
	}
	return true;
}

bool is_absolute_url(const String &p_value) {
	const int colon = p_value.find(":");
	if (colon <= 0 || colon == p_value.length() - 1) {
		return false;
	}
	for (int i = 0; i < colon; i++) {
		const char32_t c = p_value[i];
		const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
		if (!(alpha || (i > 0 && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.')))) {
			return false;
		}
	}
	for (int i = 0; i < p_value.length(); i++) {
		if (p_value[i] <= ' ') {
			return false;
		}
	}
	return true;
}

// 4.10.5.1: ISO formats of the date and time types, just enough to tell a value from a malformed one.
bool digits(const String &p_s, int p_from, int p_count) {
	if (p_from + p_count > p_s.length()) {
		return false;
	}
	for (int i = p_from; i < p_from + p_count; i++) {
		if (p_s[i] < '0' || p_s[i] > '9') {
			return false;
		}
	}
	return true;
}

int days_in_month(int p_year, int p_month) {
	static const int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (p_month == 2 && ((p_year % 4 == 0 && p_year % 100 != 0) || p_year % 400 == 0)) {
		return 29;
	}
	return d[CLAMP(p_month, 1, 12) - 1];
}

bool valid_date(const String &p_s) {
	if (p_s.length() != 10 || !digits(p_s, 0, 4) || p_s[4] != '-' || !digits(p_s, 5, 2) || p_s[7] != '-' || !digits(p_s, 8, 2)) {
		return false;
	}
	const int y = p_s.substr(0, 4).to_int(), m = p_s.substr(5, 2).to_int(), d = p_s.substr(8, 2).to_int();
	return y >= 1 && m >= 1 && m <= 12 && d >= 1 && d <= days_in_month(y, m);
}

bool valid_time(const String &p_s) {
	if (p_s.length() < 5 || !digits(p_s, 0, 2) || p_s[2] != ':' || !digits(p_s, 3, 2)) {
		return false;
	}
	if (p_s.substr(0, 2).to_int() > 23 || p_s.substr(3, 2).to_int() > 59) {
		return false;
	}
	if (p_s.length() == 5) {
		return true;
	}
	if (p_s.length() < 8 || p_s[5] != ':' || !digits(p_s, 6, 2) || p_s.substr(6, 2).to_int() > 59) {
		return false;
	}
	if (p_s.length() == 8) {
		return true;
	}
	return p_s[8] == '.' && p_s.length() > 9 && p_s.length() <= 12 && digits(p_s, 9, p_s.length() - 9);
}

bool valid_month(const String &p_s) {
	return p_s.length() == 7 && digits(p_s, 0, 4) && p_s[4] == '-' && digits(p_s, 5, 2) && p_s.substr(5, 2).to_int() >= 1 && p_s.substr(5, 2).to_int() <= 12 && p_s.substr(0, 4).to_int() >= 1;
}

bool valid_week(const String &p_s) {
	if (p_s.length() != 8 || !digits(p_s, 0, 4) || p_s[4] != '-' || p_s[5] != 'W' || !digits(p_s, 6, 2)) {
		return false;
	}
	const int w = p_s.substr(6, 2).to_int();
	return w >= 1 && w <= 53 && p_s.substr(0, 4).to_int() >= 1;
}

bool valid_datetime_local(const String &p_s) {
	const int t = p_s.find("T") >= 0 ? p_s.find("T") : p_s.find(" ");
	return t == 10 && valid_date(p_s.substr(0, 10)) && valid_time(p_s.substr(11));
}

String input_type(const Dom &p_dom, NodeId p_node) {
	const String *t = p_dom.get_attribute(p_node, SNAME("type"));
	const String type = t ? t->strip_edges().to_lower() : String();
	return type.is_empty() ? String("text") : type;
}

String attribute_of(const Dom &p_dom, NodeId p_node, const StringName &p_name) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	return v ? *v : String();
}

bool is_number_text(const String &p_s) {
	const String t = p_s.strip_edges();
	return !t.is_empty() && t.is_valid_float() && !t.ends_with(".") && !t.begins_with("+");
}

String number_text(double p_value) {
	p_value = Math::snapped(p_value, 1e-9);
	if (Math::is_equal_approx(p_value, Math::round(p_value)) && Math::abs(p_value) < 1e15) {
		return itos((int64_t)Math::round(p_value));
	}
	String s = String::num(p_value, 9);
	if (s.contains(".")) {
		while (s.ends_with("0")) {
			s = s.substr(0, s.length() - 1);
		}
		if (s.ends_with(".")) {
			s = s.substr(0, s.length() - 1);
		}
	}
	return s;
}

bool is_disabled_node(const Dom &p_dom, NodeId p_node) {
	return (p_dom.get(p_node).state & STATE_DISABLED) || p_dom.has_attribute(p_node, SNAME("disabled"));
}

} // namespace

// The radio buttons that share p_name within the form p_form (INVALID_NODE: none), from one walk of the document made again only when its
// content changed (a name, a type, a form attribute or a node in or out all count as content; what is checked is read when asked).
const LocalVector<NodeId> *FormControls::_radio_group(const Dom &p_dom, NodeId p_form, const String &p_name, bool p_inert) {
	if (radio_groups_dom != &p_dom || radio_groups_version != p_dom.get_content_version()) {
		radio_groups.clear();
		radio_groups_dom = &p_dom;
		radio_groups_version = p_dom.get_content_version();
		for (NodeId n = p_dom.next_in_tree_order(p_dom.get_document(), p_dom.get_document()); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_dom.get_document())) {
			g_radio_visits++;
			if (p_dom.get(n).tag == SNAME("input") && !p_dom.get(n).internal && input_type(p_dom, n) == "radio") {
				const String name = attribute_of(p_dom, n, SNAME("name"));
				if (!name.is_empty()) {
					radio_groups[String::num_int64(find_form(p_dom, n)) + (p_dom.get(n).inert ? "\ni\n" : "\n") + name].push_back(n);
				}
			}
		}
	}
	return radio_groups.getptr(String::num_int64(p_form) + (p_inert ? "\ni\n" : "\n") + p_name);
}

uint64_t FormControls::get_pattern_parse_count() {
	return g_pattern_parses;
}

uint64_t FormControls::get_radio_visit_count() {
	return g_radio_visits;
}

// ---------------------------------------------------------------------------------------------------------------------
// Validity

bool FormControls::will_validate(const Dom &p_dom, NodeId p_node) {
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT || p_dom.get(p_node).internal) {
		return false;
	}
	const StringName &tag = p_dom.get(p_node).tag;
	if (tag != SNAME("input") && tag != SNAME("select") && tag != SNAME("textarea")) {
		return false;
	}
	if (is_disabled_node(p_dom, p_node)) {
		return false;
	}
	if (tag == SNAME("input")) {
		const String t = input_type(p_dom, p_node);
		if (t == "hidden" || t == "button" || t == "submit" || t == "reset" || t == "image") {
			return false;
		}
		if (p_dom.has_attribute(p_node, SNAME("readonly")) && t != "checkbox" && t != "radio" && t != "range" && t != "color" && t != "file") {
			return false;
		}
	}
	if (tag == SNAME("textarea") && p_dom.has_attribute(p_node, SNAME("readonly"))) {
		return false;
	}
	// A datalist's descendants are barred too.
	for (NodeId a = p_dom.get(p_node).parent; a != INVALID_NODE; a = p_dom.get(a).parent) {
		if (p_dom.get(a).tag == SNAME("datalist")) {
			return false;
		}
	}
	return true;
}

Validity FormControls::get_validity(HtmlView &p_view, NodeId p_node) {
	Validity v;
	Dom &dom = p_view.dom;
	if (!will_validate(dom, p_node)) {
		return v;
	}
	if (State *st = states.getptr(p_node)) {
		if (st->generation == dom.get(p_node).generation && !st->custom_validity.is_empty()) {
			v.custom_error = true;
		}
	}
	const StringName &tag = dom.get(p_node).tag;
	const bool required = dom.has_attribute(p_node, SNAME("required"));
	if (tag == SNAME("select")) {
		if (required) {
			LocalVector<NodeId> options;
			collect_options(dom, p_node, options);
			bool any = false;
			const bool multiple = dom.has_attribute(p_node, SNAME("multiple"));
			const NodeId selected = selected_option(dom, p_node);
			for (NodeId o : options) {
				const bool on = dom.has_attribute(o, SNAME("selected")) || (!multiple && o == selected);
				if (on && !is_disabled_node(dom, o)) {
					// The placeholder label option (the first, with the empty value) does not count.
					const bool placeholder = !multiple && o == options[0] && option_value(dom, o).is_empty();
					any = any || !placeholder;
				}
			}
			v.value_missing = !any;
		}
		return v;
	}
	if (tag == SNAME("textarea")) {
		const String value = get_value(p_view, p_node);
		v.value_missing = required && value.is_empty();
		const int min = attribute_of(dom, p_node, SNAME("minlength")).strip_edges().is_valid_int() ? attribute_of(dom, p_node, SNAME("minlength")).strip_edges().to_int() : -1;
		const int max = attribute_of(dom, p_node, SNAME("maxlength")).strip_edges().is_valid_int() ? attribute_of(dom, p_node, SNAME("maxlength")).strip_edges().to_int() : -1;
		v.too_short = min > 0 && !value.is_empty() && value.length() < min;
		v.too_long = max >= 0 && value.length() > max;
		return v;
	}
	const String type = input_type(dom, p_node);
	const String value = get_value(p_view, p_node);
	if (type == "checkbox") {
		v.value_missing = required && !get_checked(p_view, p_node);
		return v;
	}
	if (type == "radio") {
		if (get_checked(p_view, p_node)) {
			return v;
		}
		// Required on any member of the group, and none of the group checked.
		const String group = attribute_of(dom, p_node, SNAME("name"));
		const NodeId form = find_form(dom, p_node);
		bool group_required = required;
		bool group_checked = false;
		if (!group.is_empty()) {
			if (const LocalVector<NodeId> *members = _radio_group(dom, form, group, dom.get(p_node).inert)) {
				for (const NodeId n : *members) {
					if (!dom.is_alive(n)) {
						continue;
					}
					group_required = group_required || dom.has_attribute(n, SNAME("required"));
					group_checked = group_checked || get_checked(p_view, n);
				}
			}
		}
		v.value_missing = group_required && !group_checked;
		return v;
	}
	if (type == "range" || type == "color") {
		return v; // Always has a value.
	}
	if (type == "file") {
		v.value_missing = required && value.is_empty();
		return v;
	}
	v.value_missing = required && value.is_empty();
	const int min_len = attribute_of(dom, p_node, SNAME("minlength")).strip_edges().is_valid_int() ? attribute_of(dom, p_node, SNAME("minlength")).strip_edges().to_int() : -1;
	const int max_len = attribute_of(dom, p_node, SNAME("maxlength")).strip_edges().is_valid_int() ? attribute_of(dom, p_node, SNAME("maxlength")).strip_edges().to_int() : -1;
	const bool texty = type == "text" || type == "search" || type == "url" || type == "tel" || type == "email" || type == "password";
	if (texty) {
		v.too_short = min_len > 0 && !value.is_empty() && value.length() < min_len;
		v.too_long = max_len >= 0 && value.length() > max_len;
	}
	if (value.is_empty()) {
		return v;
	}
	if (texty) {
		const String pattern = attribute_of(dom, p_node, SNAME("pattern"));
		if (!pattern.is_empty() && type != "email" ? !pattern_matches(pattern, value) : (!pattern.is_empty() && !pattern_matches(pattern, value))) {
			v.pattern_mismatch = true;
		}
	}
	if (type == "email") {
		if (dom.has_attribute(p_node, SNAME("multiple"))) {
			for (const String &part : value.split(",", false)) {
				v.type_mismatch = v.type_mismatch || !is_email(part.strip_edges());
			}
		} else {
			v.type_mismatch = !is_email(value);
		}
	} else if (type == "url") {
		v.type_mismatch = !is_absolute_url(value);
	} else if (type == "number") {
		if (!is_number_text(value)) {
			v.bad_input = true;
		} else {
			const double n = value.strip_edges().to_float();
			const String mn = attribute_of(dom, p_node, SNAME("min")), mx = attribute_of(dom, p_node, SNAME("max"));
			v.range_underflow = is_number_text(mn) && n < mn.strip_edges().to_float();
			v.range_overflow = is_number_text(mx) && n > mx.strip_edges().to_float();
			const String step = attribute_of(dom, p_node, SNAME("step")).strip_edges().to_lower();
			if (step != "any") {
				const double s = is_number_text(step) && step.to_float() > 0.0 ? step.to_float() : 1.0;
				const double base = is_number_text(mn) ? mn.strip_edges().to_float() : (is_number_text(attribute_of(dom, p_node, SNAME("value"))) ? attribute_of(dom, p_node, SNAME("value")).strip_edges().to_float() : 0.0);
				const double q = (n - base) / s;
				v.step_mismatch = Math::abs(q - Math::round(q)) > 1e-7;
			}
		}
	} else if (type == "date" || type == "time" || type == "month" || type == "week" || type == "datetime-local") {
		const bool ok = type == "date" ? valid_date(value) : (type == "time" ? valid_time(value) : (type == "month" ? valid_month(value) : (type == "week" ? valid_week(value) : valid_datetime_local(value))));
		if (!ok) {
			v.bad_input = true;
		} else {
			// The ISO forms of one type order as strings.
			const String mn = attribute_of(dom, p_node, SNAME("min")), mx = attribute_of(dom, p_node, SNAME("max"));
			const String norm = value.replace(" ", "T");
			v.range_underflow = !mn.is_empty() && norm < mn.replace(" ", "T");
			v.range_overflow = !mx.is_empty() && norm > mx.replace(" ", "T");
		}
	}
	return v;
}

String FormControls::validation_message(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const Validity v = get_validity(p_view, p_node);
	if (v.is_valid()) {
		return String();
	}
	if (v.custom_error) {
		return states[p_node].custom_validity;
	}
	const StringName &tag = dom.get(p_node).tag;
	const String type = tag == SNAME("input") ? input_type(dom, p_node) : String();
	const String value = get_value(p_view, p_node);
	if (v.value_missing) {
		if (tag == SNAME("select")) {
			return "Please select an item in the list.";
		}
		if (type == "checkbox") {
			return "Please check this box if you want to proceed.";
		}
		if (type == "radio") {
			return "Please select one of these options.";
		}
		if (type == "file") {
			return "Please select a file.";
		}
		return "Please fill out this field.";
	}
	if (v.type_mismatch) {
		return type == "email" ? "Please enter an email address." : "Please enter a URL.";
	}
	if (v.pattern_mismatch) {
		const String title = attribute_of(dom, p_node, SNAME("title"));
		return title.is_empty() ? String("Please match the requested format.") : "Please match the requested format: " + title;
	}
	if (v.too_short) {
		const int n = attribute_of(dom, p_node, SNAME("minlength")).strip_edges().to_int();
		return vformat("Please lengthen this text to %d characters or more (you are currently using %d character%s).", n, value.length(), value.length() == 1 ? "" : "s");
	}
	if (v.too_long) {
		const int n = attribute_of(dom, p_node, SNAME("maxlength")).strip_edges().to_int();
		return vformat("Please shorten this text to %d characters or less (you are currently using %d characters).", n, value.length());
	}
	if (v.bad_input) {
		return type == "number" ? "Please enter a number." : "Please enter a valid value.";
	}
	if (v.range_underflow) {
		return "Value must be greater than or equal to " + attribute_of(dom, p_node, SNAME("min")).strip_edges() + ".";
	}
	if (v.range_overflow) {
		return "Value must be less than or equal to " + attribute_of(dom, p_node, SNAME("max")).strip_edges() + ".";
	}
	if (v.step_mismatch) {
		const String mn = attribute_of(dom, p_node, SNAME("min"));
		const double s = is_number_text(attribute_of(dom, p_node, SNAME("step"))) ? attribute_of(dom, p_node, SNAME("step")).strip_edges().to_float() : 1.0;
		const double base = is_number_text(mn) ? mn.strip_edges().to_float() : 0.0;
		const double n = value.strip_edges().to_float();
		const double low = base + Math::floor((n - base) / s) * s;
		return "Please enter a valid value. The two nearest valid values are " + number_text(low) + " and " + number_text(low + s) + ".";
	}
	return "Please enter a valid value.";
}

void FormControls::set_custom_validity(HtmlView &p_view, NodeId p_node, const String &p_message) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	_state(dom, p_node).custom_validity = p_message;
	update_validity(p_view, p_node);
}

// ---------------------------------------------------------------------------------------------------------------------
// States

void FormControls::update_validity(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	if (!will_validate(dom, p_node)) {
		dom.set_state(p_node, STATE_INVALID | STATE_USER_INVALID | STATE_USER_VALID | STATE_OUT_OF_RANGE, false);
		return;
	}
	const Validity v = get_validity(p_view, p_node);
	const State *st = states.getptr(p_node);
	const bool interacted = st && st->generation == dom.get(p_node).generation && st->interacted;
	dom.set_state(p_node, STATE_INVALID, !v.is_valid());
	dom.set_state(p_node, STATE_OUT_OF_RANGE, v.range_underflow || v.range_overflow);
	dom.set_state(p_node, STATE_USER_INVALID, interacted && !v.is_valid());
	dom.set_state(p_node, STATE_USER_VALID, interacted && v.is_valid());
}

void FormControls::sync_validity(HtmlView &p_view, const LocalVector<NodeId> &p_controls, const LocalVector<NodeId> &p_forms) {
	Dom &dom = p_view.dom;
	for (NodeId n : p_controls) {
		if (dom.is_alive(n)) {
			update_validity(p_view, n);
		}
	}
	// The forms that own an invalid control: each control is asked for its form once, not once for every form.
	HashSet<NodeId> invalid_forms;
	for (NodeId n : p_controls) {
		if (dom.is_alive(n) && (dom.get(n).state & STATE_INVALID)) {
			const NodeId owner = find_form(dom, n);
			if (owner != INVALID_NODE) {
				invalid_forms.insert(owner);
			}
		}
	}
	for (NodeId f : p_forms) {
		if (dom.is_alive(f)) {
			dom.set_state(f, STATE_INVALID, invalid_forms.has(f));
		}
	}
}

void FormControls::note_event(HtmlView &p_view, const String &p_type, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || !will_validate(dom, p_node)) {
		return;
	}
	if (p_type == "change") {
		_state(dom, p_node).interacted = true;
	} else if (p_type == "input") {
		_state(dom, p_node).edited_since_focus = true;
	} else {
		return;
	}
	if (bubble_node == p_node && p_type == "input") {
		hide_bubble(p_view);
	}
	refresh_validity(p_view, p_node);
}

void FormControls::refresh_validity(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	cost_stats.validity_refreshes++;
	update_validity(p_view, p_node);
	// The form's state follows its controls.
	const NodeId form = find_form(dom, p_node);
	if (form != INVALID_NODE) {
		bool invalid = false;
		for (NodeId n = dom.next_in_tree_order(form, form); n != INVALID_NODE; n = dom.next_in_tree_order(n, form)) {
			if (will_validate(dom, n) && !dom.reaches_out(n, form) && (dom.get(n).state & STATE_INVALID)) {
				invalid = true;
				break;
			}
		}
		dom.set_state(form, STATE_INVALID, invalid);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// checkValidity(), reportValidity(), submission, reset

void FormControls::_controls_of(const Dom &p_dom, NodeId p_node, LocalVector<NodeId> &r_controls) const {
	if (p_dom.get(p_node).tag == SNAME("form")) {
		for (NodeId n = p_dom.next_in_tree_order(p_dom.get_document(), p_dom.get_document()); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_dom.get_document())) {
			if (p_dom.get(n).type == NODE_ELEMENT && !p_dom.get(n).internal && will_validate(p_dom, n) && find_form(p_dom, n) == p_node) {
				r_controls.push_back(n);
			}
		}
	} else if (will_validate(p_dom, p_node)) {
		r_controls.push_back(p_node);
	}
}

bool FormControls::check_validity(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node)) {
		return true;
	}
	LocalVector<NodeId> controls;
	_controls_of(dom, p_node, controls);
	bool all_valid = true;
	for (NodeId c : controls) {
		if (!get_validity(p_view, c).is_valid()) {
			all_valid = false;
			// `invalid` is cancelable and does not bubble.
			p_view._fire("invalid", c, false, true);
		}
	}
	return all_valid;
}

bool FormControls::report_validity(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node)) {
		return true;
	}
	LocalVector<NodeId> controls;
	_controls_of(dom, p_node, controls);
	NodeId first = INVALID_NODE;
	NodeId first_invalid = INVALID_NODE;
	bool all_valid = true;
	for (NodeId c : controls) {
		if (get_validity(p_view, c).is_valid()) {
			continue;
		}
		all_valid = false;
		_state(dom, c).interacted = true;
		update_validity(p_view, c);
		const bool proceed = p_view._fire("invalid", c, false, true);
		if (proceed && first == INVALID_NODE) {
			first = c; // The first control whose `invalid` the page left alone is the one that is shown.
		}
		if (first_invalid == INVALID_NODE) {
			first_invalid = c;
		}
	}
	if (first_invalid != INVALID_NODE) {
		p_view._ui_sound(ComputedStyle::SOUND_ERROR, first_invalid); // -godot-sound-error: a blocked submit, or reportValidity()
	}
	if (first != INVALID_NODE) {
		p_view.focus_node(first, true);
		show_bubble(p_view, first);
	}
	return all_valid;
}

bool FormControls::request_submit(HtmlView &p_view, NodeId p_form, NodeId p_submitter) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_form) || (p_submitter != INVALID_NODE && dom.is_alive(p_submitter) && dom.reaches_out(p_submitter, p_form))) {
		return false;
	}
	const bool skip = dom.has_attribute(p_form, SNAME("novalidate")) || (p_submitter != INVALID_NODE && dom.is_alive(p_submitter) && dom.has_attribute(p_submitter, SNAME("formnovalidate")));
	if (!skip && !report_validity(p_view, p_form)) {
		return false;
	}
	if (!p_view._fire("submit", p_form, true, true)) {
		return true; // preventDefault(): the page handles it
	}
	// <form method="dialog"> (or the submitter's formmethod) closes the dialog it is in, with the submitter's value as the
	// dialog's return value (HTML Standard 4.10.21.3: with no submitter the return value is left as it was).
	String method;
	if (p_submitter != INVALID_NODE && dom.is_alive(p_submitter)) {
		if (const String *fm = dom.get_attribute(p_submitter, SNAME("formmethod"))) {
			method = fm->strip_edges().to_lower();
		}
	}
	if (method.is_empty()) {
		if (const String *m = dom.get_attribute(p_form, SNAME("method"))) {
			method = m->strip_edges().to_lower();
		}
	}
	if (method == "dialog") {
		static const StringName dialog_tag("dialog");
		for (NodeId a = dom.get(p_form).parent; a != INVALID_NODE; a = dom.get(a).parent) {
			if (dom.get(a).tag == dialog_tag) {
				if (p_view.dialog_is_open(a)) {
					String value;
					const String *v = p_submitter != INVALID_NODE && dom.is_alive(p_submitter) ? dom.get_attribute(p_submitter, SNAME("value")) : nullptr;
					if (v) {
						value = *v;
						p_view.dialog_close(a, &value);
					} else {
						p_view.dialog_close(a);
					}
				}
				break;
			}
		}
	}
	return true;
}

void FormControls::reset_form(HtmlView &p_view, NodeId p_form) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_form) || !p_view._fire("reset", p_form, true, true)) {
		return;
	}
	for (NodeId n = dom.next_in_tree_order(p_form, p_form); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_form)) {
		if (dom.get(n).type != NODE_ELEMENT || dom.get(n).internal) {
			continue;
		}
		reset_control(p_view, n);
	}
	// Controls of the form that sit outside it (the `form` attribute).
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && !dom.get(n).internal && dom.has_attribute(n, SNAME("form")) && find_form(dom, n) == p_form) {
			reset_control(p_view, n);
		}
	}
	hide_bubble(p_view);
	p_view.queue_update();
}

void FormControls::reset_control(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const Kind kind = kind_of(dom, p_node);
	if (kind == KIND_NONE && dom.get(p_node).tag != SNAME("input")) {
		return;
	}
	HashMap<NodeId, Defaults>::Iterator it = defaults.find(p_node);
	if (!it || it->value.generation != dom.get(p_node).generation) {
		return;
	}
	const Defaults &d = it->value;
	switch (kind) {
		case KIND_SELECT: {
			LocalVector<NodeId> options;
			collect_options(dom, p_node, options);
			for (NodeId o : options) {
				const bool on = d.selected.has(o);
				if (dom.has_attribute(o, SNAME("selected")) != on) {
					if (on) {
						dom.set_attribute(o, SNAME("selected"), String());
					} else {
						dom.remove_attribute(o, SNAME("selected"));
					}
				}
			}
		} break;
		case KIND_CHECKBOX:
		case KIND_RADIO:
			set_checked(p_view, p_node, d.checked);
			break;
		case KIND_BUTTON:
			break;
		default:
			if (dom.get(p_node).tag == SNAME("input") || dom.get(p_node).tag == SNAME("textarea")) {
				set_value(p_view, p_node, d.value);
			}
			break;
	}
	if (State *st = states.getptr(p_node)) {
		st->interacted = false;
	}
	update_validity(p_view, p_node);
}

void FormControls::_remember_defaults(const Dom &p_dom, NodeId p_node) {
	const StringName &tag = p_dom.get(p_node).tag;
	HashMap<NodeId, Defaults>::Iterator it = defaults.find(p_node);
	if (it && it->value.generation == p_dom.get(p_node).generation) {
		return;
	}
	Defaults d;
	d.generation = p_dom.get(p_node).generation;
	if (tag == SNAME("select")) {
		LocalVector<NodeId> options;
		collect_options(p_dom, p_node, options);
		for (NodeId o : options) {
			if (p_dom.has_attribute(o, SNAME("selected"))) {
				d.selected.push_back(o);
			}
		}
	} else if (tag == SNAME("textarea")) {
		d.value = p_dom.get_text_content(p_node);
	} else {
		d.value = attribute_of(p_dom, p_node, SNAME("value"));
		d.checked = p_dom.has_attribute(p_node, SNAME("checked"));
	}
	defaults[p_node] = d;
}

// ---------------------------------------------------------------------------------------------------------------------
// The message bubble

void FormControls::show_bubble(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	hide_bubble(p_view);
	bubble_node = p_node;
	bubble_generation = dom.get(p_node).generation;
	bubble_message = validation_message(p_view, p_node);
	bubble_started_ms = p_view.interaction_msec();
	_sync_bubble(p_view, p_node);
	p_view.queue_update();
}

void FormControls::hide_bubble(HtmlView &p_view) {
	if (bubble_node == INVALID_NODE) {
		return;
	}
	const NodeId node = bubble_node;
	const bool alive = p_view.dom.is_alive(node, bubble_generation);
	bubble_node = INVALID_NODE;
	if (alive) {
		_sync_bubble(p_view, node);
	}
	p_view.queue_update();
}

NodeId FormControls::bubble_part(const Dom &p_dom, NodeId p_host) {
	for (NodeId c = p_dom.get(p_host).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).internal && p_dom.get(c).tag == SNAME("-godot-pe-validation-bubble")) {
			return c;
		}
	}
	return INVALID_NODE;
}

// The bubble is a part of the control that is showing its message: made while it shows, gone after.
void FormControls::_sync_bubble(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const NodeId part = bubble_part(dom, p_node);
	const bool want = bubble_node == p_node && dom.is_alive(p_node, bubble_generation);
	if (!want) {
		if (part != INVALID_NODE) {
			p_view.notify_subtree_removed(part);
			dom.destroy_subtree(part);
		}
		return;
	}
	NodeId b = part;
	if (b == INVALID_NODE) {
		b = dom.create_internal(p_node, SNAME("-godot-pe-validation-bubble"));
		dom.top_layer_add(b);
	}
	NodeId text = INVALID_NODE;
	for (NodeId c = dom.get(b).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type == NODE_TEXT) {
			text = c;
		}
	}
	if (text == INVALID_NODE) {
		text = dom.create_text(bubble_message);
		dom.get_mut(text).internal = true;
		dom.append_child(b, text);
	} else if (dom.get(text).text != bubble_message) {
		dom.set_text(text, bubble_message);
	}
	dom.set_state(b, STATE_OPEN, true);
}

bool FormControls::place_bubble(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (bubble_node == INVALID_NODE) {
		return false;
	}
	if (!dom.is_alive(bubble_node, bubble_generation)) {
		bubble_node = INVALID_NODE;
		return false;
	}
	const NodeId part = bubble_part(dom, bubble_node);
	if (part == INVALID_NODE) {
		return false;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(part);
	if (!it || it->value >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Box &bb = p_view.layout_tree.boxes[it->value];
	const Rect2 area = p_view._popup_area(part); // the view, or the viewport when the bubble is laid out there (task 632): left and top count from its corner
	Rect2 host = p_view._rect_of(bubble_node, true);
	host.position -= area.position;
	const Size2 view = area.size;
	const float arrow = 6.0f;
	// Under the control; above it when it does not fit.
	const bool below = host.position.y + host.size.y + arrow + bb.border_rect.size.y <= view.y || host.position.y < bb.border_rect.size.y + arrow;
	float top = below ? host.position.y + host.size.y + arrow : host.position.y - arrow - bb.border_rect.size.y;
	top = CLAMP(top, 0.0f, MAX(0.0f, view.y - bb.border_rect.size.y));
	const float left = CLAMP(host.position.x, 0.0f, MAX(0.0f, view.x - bb.border_rect.size.x));
	const String style = vformat("left:%spx;top:%spx", String::num(left, 2), String::num(top, 2));
	const String *cur = dom.get_attribute(part, SNAME("style"));
	if (!cur || *cur != style) {
		dom.set_attribute(part, SNAME("style"), style);
		return true;
	}
	return false;
}

} // namespace HtmlUI
