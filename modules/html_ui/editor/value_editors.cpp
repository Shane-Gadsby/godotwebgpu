/**************************************************************************/
/*  value_editors.cpp                                                     */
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

#include "value_editors.h"

#include "layout_model.h"

#include "core/math/math_funcs.h"

using namespace HtmlUI;

namespace {

struct Token {
	int begin = 0;
	int end = 0;
	String text;
};

bool _is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r';
}

// The top-level words of a value (a function stays one word), with where each is. Commas separate and are not words.
Vector<Token> _tokens(const String &p_value, bool p_commas_split = true) {
	Vector<Token> out;
	int depth = 0;
	int start = -1;
	auto flush = [&](int p_end) {
		if (start >= 0) {
			Token t;
			t.begin = start;
			t.end = p_end;
			t.text = p_value.substr(start, p_end - start);
			out.push_back(t);
			start = -1;
		}
	};
	for (int i = 0; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth = MAX(0, depth - 1);
		}
		if (depth == 0 && (_is_space(c) || (p_commas_split && c == ','))) {
			flush(i);
			continue;
		}
		if (start < 0) {
			start = i;
		}
	}
	flush(p_value.length());
	return out;
}

// The comma separated items of a value, trimmed, with where each is.
Vector<Token> _items(const String &p_value) {
	Vector<Token> out;
	int depth = 0;
	int start = 0;
	auto push = [&](int p_end) {
		int b = start, e = p_end;
		while (b < e && _is_space(p_value[b])) {
			b++;
		}
		while (e > b && _is_space(p_value[e - 1])) {
			e--;
		}
		if (e > b) {
			Token t;
			t.begin = b;
			t.end = e;
			t.text = p_value.substr(b, e - b);
			out.push_back(t);
		}
		start = p_end + 1;
	};
	for (int i = 0; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth = MAX(0, depth - 1);
		} else if (c == ',' && depth == 0) {
			push(i);
		}
	}
	push(p_value.length());
	return out;
}

// A number with a unit: `12px`, `-0.5turn`, `50%`, `0`. The unit is empty for a bare number.
bool _split_number(const String &p_text, float &r_number, String &r_unit) {
	int i = 0;
	const int n = p_text.length();
	if (i < n && (p_text[i] == '+' || p_text[i] == '-')) {
		i++;
	}
	bool digits = false;
	while (i < n && ((p_text[i] >= '0' && p_text[i] <= '9') || p_text[i] == '.')) {
		digits = true;
		i++;
	}
	if (!digits) {
		return false;
	}
	if (i < n && (p_text[i] == 'e' || p_text[i] == 'E') && i + 1 < n && ((p_text[i + 1] >= '0' && p_text[i + 1] <= '9') || p_text[i + 1] == '-')) {
		i += 2; // An exponent: 1e3. (`1em` is the unit em, so the letter must be followed by a digit or a minus.)
		while (i < n && p_text[i] >= '0' && p_text[i] <= '9') {
			i++;
		}
	}
	const String number = p_text.substr(0, i);
	if (!number.is_valid_float()) {
		return false;
	}
	r_number = number.to_float();
	r_unit = p_text.substr(i);
	for (int k = 0; k < r_unit.length(); k++) {
		const char32_t c = r_unit[k];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '%')) {
			return false;
		}
	}
	r_unit = r_unit.to_lower();
	return true;
}

bool _is_function(const String &p_text, const String &p_name) {
	return p_text.to_lower().begins_with(p_name + "(") && p_text.ends_with(")");
}

String _args_of(const String &p_function) {
	const int open = p_function.find_char('(');
	return p_function.substr(open + 1, p_function.length() - open - 2);
}

String _num(float p_value) {
	return LayoutModel::format_number(p_value);
}

// Up to four decimals, for the units a quarter of a turn or a radian needs them in.
String _num4(float p_value) {
	const double v = Math::round(double(p_value) * 10000.0) / 10000.0;
	if (Math::abs(v) < 0.00005) {
		return "0";
	}
	String s = String::num(v, 4);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

} // namespace

// ---- Angle ----

bool ValueEditors::parse_angle(const String &p_text, Angle &r_angle) {
	float number = 0.0f;
	String unit;
	if (!_split_number(p_text.strip_edges(), number, unit)) {
		return false;
	}
	if (unit != "deg" && unit != "rad" && unit != "grad" && unit != "turn") {
		return false;
	}
	r_angle.value = number;
	r_angle.unit = unit;
	return true;
}

String ValueEditors::format_angle(const Angle &p_angle) {
	return (p_angle.unit == "rad" || p_angle.unit == "turn" ? _num4(p_angle.value) : _num(p_angle.value)) + p_angle.unit;
}

float ValueEditors::angle_to_degrees(const Angle &p_angle) {
	if (p_angle.unit == "rad") {
		return Math::rad_to_deg(p_angle.value);
	}
	if (p_angle.unit == "grad") {
		return p_angle.value * 0.9f;
	}
	if (p_angle.unit == "turn") {
		return p_angle.value * 360.0f;
	}
	return p_angle.value;
}

ValueEditors::Angle ValueEditors::angle_from_degrees(float p_degrees, const String &p_unit) {
	Angle a;
	a.unit = p_unit;
	if (p_unit == "rad") {
		a.value = Math::deg_to_rad(p_degrees);
	} else if (p_unit == "grad") {
		a.value = p_degrees / 0.9f;
	} else if (p_unit == "turn") {
		a.value = p_degrees / 360.0f;
	} else {
		a.unit = "deg";
		a.value = p_degrees;
	}
	// Two decimals show in the text; a radian or a turn needs more to keep the direction.
	const float scale = a.unit == "deg" || a.unit == "grad" ? 100.0f : 10000.0f;
	a.value = Math::round(a.value * scale) / scale;
	return a;
}

// ---- Shadow ----

static bool _parse_length(const String &p_text, ValueEditors::Length &r_length) {
	float number = 0.0f;
	String unit;
	if (!_split_number(p_text, number, unit)) {
		return false;
	}
	if (unit.is_empty() && number != 0) {
		return false; // A bare number is only a length when it is 0.
	}
	if (unit == "deg" || unit == "rad" || unit == "grad" || unit == "turn" || unit == "s" || unit == "ms") {
		return false;
	}
	r_length.value = number;
	r_length.unit = unit;
	return true;
}

String ValueEditors::format_length(const Length &p_length) {
	if (p_length.value == 0 && p_length.unit.is_empty()) {
		return "0";
	}
	return _num(p_length.value) + p_length.unit;
}

bool ValueEditors::parse_shadow(const String &p_text, Shadow &r_shadow) {
	Shadow s;
	Vector<Length> lengths;
	for (const Token &t : _tokens(p_text.strip_edges(), false)) {
		const String lower = t.text.to_lower();
		if (lower == "inset") {
			s.inset = true;
			continue;
		}
		const char32_t c = t.text[0];
		if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
			Length l;
			if (!_parse_length(lower, l)) {
				return false;
			}
			lengths.push_back(l);
			continue;
		}
		if (lower.begins_with("calc(") || lower.begins_with("min(") || lower.begins_with("max(") || lower.begins_with("clamp(") || lower == "none") {
			return false;
		}
		if (s.has_color) {
			return false;
		}
		s.has_color = true;
		s.color = t.text;
	}
	if (lengths.size() < 2 || lengths.size() > 4) {
		return false;
	}
	s.x = lengths[0];
	s.y = lengths[1];
	if (lengths.size() > 2) {
		s.blur = lengths[2];
		s.has_blur = true;
	}
	if (lengths.size() > 3) {
		s.spread = lengths[3];
		s.has_spread = true;
	}
	r_shadow = s;
	return true;
}

String ValueEditors::format_shadow(const Shadow &p_shadow, bool p_with_spread) {
	String out;
	if (p_shadow.inset && p_with_spread) {
		out = "inset ";
	}
	out += format_length(p_shadow.x) + " " + format_length(p_shadow.y);
	const bool spread = p_with_spread && (p_shadow.has_spread || p_shadow.spread.value != 0);
	if (p_shadow.has_blur || p_shadow.blur.value != 0 || spread) {
		out += " " + format_length(p_shadow.blur);
	}
	if (spread) {
		out += " " + format_length(p_shadow.spread);
	}
	if (p_shadow.has_color && !p_shadow.color.is_empty()) {
		out += " " + p_shadow.color;
	}
	return out;
}

// ---- Easing ----

namespace {

struct EasingPreset {
	const char *name;
	float p[4];
};

const EasingPreset EASING_PRESETS[] = {
	{ "ease", { 0.25f, 0.1f, 0.25f, 1.0f } },
	{ "linear", { 0.0f, 0.0f, 1.0f, 1.0f } },
	{ "ease-in", { 0.42f, 0.0f, 1.0f, 1.0f } },
	{ "ease-out", { 0.0f, 0.0f, 0.58f, 1.0f } },
	{ "ease-in-out", { 0.42f, 0.0f, 0.58f, 1.0f } },
};

} // namespace

Vector<String> ValueEditors::easing_keywords() {
	Vector<String> out;
	for (const EasingPreset &p : EASING_PRESETS) {
		out.push_back(p.name);
	}
	return out;
}

String ValueEditors::easing_keyword(const float p_points[4]) {
	for (const EasingPreset &preset : EASING_PRESETS) {
		bool same = true;
		for (int i = 0; i < 4; i++) {
			same = same && Math::abs(preset.p[i] - p_points[i]) < 0.0005f;
		}
		if (same) {
			return preset.name;
		}
	}
	return String();
}

bool ValueEditors::parse_easing(const String &p_text, Easing &r_easing) {
	const String text = p_text.strip_edges().to_lower();
	Easing e;
	for (const EasingPreset &preset : EASING_PRESETS) {
		if (text == preset.name) {
			e.type = Easing::BEZIER;
			for (int i = 0; i < 4; i++) {
				e.p[i] = preset.p[i];
			}
			r_easing = e;
			return true;
		}
	}
	if (text == "step-start" || text == "step-end") {
		e.type = Easing::STEPS;
		e.steps = 1;
		e.jump = text == "step-start" ? "start" : "end";
		r_easing = e;
		return true;
	}
	if (_is_function(text, "cubic-bezier")) {
		const Vector<Token> args = _items(_args_of(text));
		if (args.size() != 4) {
			return false;
		}
		for (int i = 0; i < 4; i++) {
			if (!args[i].text.is_valid_float()) {
				return false;
			}
			e.p[i] = args[i].text.to_float();
		}
		if (e.p[0] < 0 || e.p[0] > 1 || e.p[2] < 0 || e.p[2] > 1) {
			return false; // The x of a control point must stay inside 0..1 or the declaration is dropped.
		}
		e.type = Easing::BEZIER;
		r_easing = e;
		return true;
	}
	if (_is_function(text, "steps")) {
		const Vector<Token> args = _items(_args_of(text));
		if (args.is_empty() || args.size() > 2 || !args[0].text.is_valid_int()) {
			return false;
		}
		e.type = Easing::STEPS;
		e.steps = args[0].text.to_int();
		if (e.steps < 1) {
			return false;
		}
		e.jump = args.size() > 1 ? args[1].text : String("end");
		if (e.jump != "start" && e.jump != "end" && e.jump != "jump-start" && e.jump != "jump-end" && e.jump != "jump-none" && e.jump != "jump-both") {
			return false;
		}
		if (e.jump == "jump-none" && e.steps < 2) {
			return false;
		}
		r_easing = e;
		return true;
	}
	return false;
}

String ValueEditors::format_easing(const Easing &p_easing) {
	if (p_easing.type == Easing::STEPS) {
		if (p_easing.jump == "end" || p_easing.jump == "jump-end" || p_easing.jump.is_empty()) {
			return vformat("steps(%d)", p_easing.steps);
		}
		return vformat("steps(%d, %s)", p_easing.steps, p_easing.jump);
	}
	const String keyword = easing_keyword(p_easing.p);
	if (!keyword.is_empty()) {
		return keyword;
	}
	return vformat("cubic-bezier(%s, %s, %s, %s)", _num(p_easing.p[0]), _num(p_easing.p[1]), _num(p_easing.p[2]), _num(p_easing.p[3]));
}

float ValueEditors::easing_value(const Easing &p_easing, float p_t) {
	const float t = CLAMP(p_t, 0.0f, 1.0f);
	if (p_easing.type == Easing::STEPS) {
		const int n = p_easing.steps;
		const float scaled = Math::floor(t * n);
		const bool start = p_easing.jump == "start" || p_easing.jump == "jump-start";
		float v = 0.0f;
		if (p_easing.jump == "jump-none") {
			v = scaled / MAX(1, n - 1);
		} else if (p_easing.jump == "jump-both") {
			v = (scaled + 1) / (n + 1);
		} else if (start) {
			v = (scaled + 1) / n;
		} else {
			v = scaled / n;
		}
		return CLAMP(v, 0.0f, 1.0f);
	}
	// x(s) = t for the curve parameter s, by bisection; the curve is monotonic in x.
	auto bezier = [&](float p_a, float p_b, float p_s) {
		const float u = 1 - p_s;
		return 3 * u * u * p_s * p_a + 3 * u * p_s * p_s * p_b + p_s * p_s * p_s;
	};
	float lo = 0, hi = 1;
	for (int i = 0; i < 40; i++) {
		const float mid = (lo + hi) / 2;
		if (bezier(p_easing.p[0], p_easing.p[2], mid) < t) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	return bezier(p_easing.p[1], p_easing.p[3], (lo + hi) / 2);
}

// ---- Gradient ----

namespace {

bool _starts_like_number(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	const char32_t c = p_text[0];
	return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+';
}

bool _is_prelude(const String &p_arg) {
	const Vector<Token> words = _tokens(p_arg, false);
	if (words.is_empty()) {
		return false;
	}
	const String first = words[0].text.to_lower();
	if (_starts_like_number(first)) {
		return true;
	}
	static const char *KEYWORDS[] = { "to", "circle", "ellipse", "closest-side", "closest-corner", "farthest-side", "farthest-corner", "at", "from", "in" };
	for (const char *k : KEYWORDS) {
		if (first == k) {
			return true;
		}
	}
	return false;
}

} // namespace

bool ValueEditors::parse_gradient(const String &p_text, Gradient &r_gradient) {
	const String text = p_text.strip_edges();
	const int open = text.find_char('(');
	if (open < 0 || !text.ends_with(")")) {
		return false;
	}
	Gradient g;
	g.function = text.substr(0, open).to_lower();
	if (g.function != "linear-gradient" && g.function != "radial-gradient" && g.function != "conic-gradient" && g.function != "repeating-linear-gradient" && g.function != "repeating-radial-gradient" && g.function != "repeating-conic-gradient") {
		return false;
	}
	Vector<Token> args = _items(text.substr(open + 1, text.length() - open - 2));
	if (args.is_empty()) {
		return false;
	}
	int first = 0;
	if (_is_prelude(args[0].text)) {
		g.prelude = args[0].text;
		first = 1;
	}
	for (int i = first; i < args.size(); i++) {
		const Vector<Token> words = _tokens(args[i].text, false);
		if (words.is_empty() || words.size() > 3) {
			return false;
		}
		GradientStop stop;
		float number = 0.0f;
		String unit;
		if (words.size() == 1 && _starts_like_number(words[0].text)) {
			if (!_split_number(words[0].text, number, unit) || unit != "%" || i == first || i == args.size() - 1) {
				return false; // A hint is a percentage between two colours.
			}
			stop.hint = true;
			stop.has_position = true;
			stop.position = number;
			g.stops.push_back(stop);
			continue;
		}
		const String lower = words[0].text.to_lower();
		if (_starts_like_number(lower) || lower.begins_with("calc(")) {
			return false;
		}
		stop.color = words[0].text;
		if (words.size() > 1) {
			if (!_split_number(words[1].text, number, unit) || !(unit == "%" || (unit.is_empty() && number == 0))) {
				return false; // Lengths along the line (px, em) stay with the text.
			}
			stop.has_position = true;
			stop.position = number;
		}
		if (words.size() > 2) {
			stop.tail = words[2].text;
		}
		g.stops.push_back(stop);
	}
	int colours = 0;
	for (const GradientStop &s : g.stops) {
		colours += s.hint ? 0 : 1;
	}
	if (colours < 2) {
		return false;
	}
	r_gradient = g;
	return true;
}

String ValueEditors::format_gradient(const Gradient &p_gradient) {
	Vector<String> parts;
	if (!p_gradient.prelude.is_empty()) {
		parts.push_back(p_gradient.prelude);
	}
	for (const GradientStop &s : p_gradient.stops) {
		if (s.hint) {
			parts.push_back(_num(s.position) + "%");
			continue;
		}
		String text = s.color;
		if (s.has_position) {
			text += " " + _num(s.position) + "%";
		}
		if (!s.tail.is_empty()) {
			text += " " + s.tail;
		}
		parts.push_back(text);
	}
	return p_gradient.function + "(" + String(", ").join(parts) + ")";
}

Vector<float> ValueEditors::resolved_positions(const Gradient &p_gradient) {
	const int n = p_gradient.stops.size();
	Vector<float> out;
	out.resize(n);
	Vector<bool> known;
	known.resize(n);
	float highest = 0;
	for (int i = 0; i < n; i++) {
		const GradientStop &s = p_gradient.stops[i];
		known.write[i] = s.has_position;
		out.write[i] = 0;
		if (s.has_position) {
			highest = MAX(highest, s.position);
			out.write[i] = s.hint ? s.position : highest;
		}
	}
	if (n == 0) {
		return out;
	}
	if (!known[0]) {
		out.write[0] = 0;
		known.write[0] = true;
	}
	if (!known[n - 1]) {
		out.write[n - 1] = MAX(100.0f, out[0]);
		known.write[n - 1] = true;
	}
	int i = 0;
	while (i < n) {
		if (known[i]) {
			i++;
			continue;
		}
		int j = i;
		while (j < n && !known[j]) {
			j++;
		}
		const float a = out[i - 1], b = out[j];
		for (int k = i; k < j; k++) {
			out.write[k] = a + (b - a) * (k - i + 1) / (j - i + 1);
		}
		i = j;
	}
	return out;
}

bool ValueEditors::gradient_angle(const Gradient &p_gradient, float &r_degrees) {
	if (p_gradient.shape() != "linear") {
		return false;
	}
	const String prelude = p_gradient.prelude.strip_edges().to_lower();
	if (prelude.is_empty()) {
		r_degrees = 180;
		return true;
	}
	Angle a;
	if (parse_angle(prelude, a)) {
		r_degrees = angle_to_degrees(a);
		return true;
	}
	struct Direction {
		const char *name;
		float degrees = 0;
	};
	static const Direction DIRECTIONS[] = { { "to top", 0 }, { "to right", 90 }, { "to bottom", 180 }, { "to left", 270 }, { "to top right", 45 }, { "to right top", 45 }, { "to bottom right", 135 }, { "to right bottom", 135 }, { "to bottom left", 225 }, { "to left bottom", 225 }, { "to top left", 315 }, { "to left top", 315 } };
	for (const Direction &d : DIRECTIONS) {
		if (prelude == d.name) {
			r_degrees = d.degrees;
			return true;
		}
	}
	return false;
}

bool ValueEditors::conic_from(const Gradient &p_gradient, float &r_degrees) {
	if (p_gradient.shape() != "conic") {
		return false;
	}
	const String prelude = p_gradient.prelude.strip_edges().to_lower();
	r_degrees = 0;
	if (prelude.is_empty() || prelude.begins_with("at ")) {
		return true;
	}
	if (!prelude.begins_with("from ")) {
		return false;
	}
	const Vector<Token> words = _tokens(prelude, false);
	Angle a;
	if (words.size() < 2 || !parse_angle(words[1].text, a)) {
		return false;
	}
	r_degrees = angle_to_degrees(a);
	return true;
}

// ---- Finding the parts ----

namespace {

bool _is_timing_word(const String &p_word) {
	const String w = p_word.to_lower();
	return w == "ease" || w == "ease-in" || w == "ease-out" || w == "ease-in-out" || w == "linear" || w == "step-start" || w == "step-end" || w.begins_with("cubic-bezier(") || w.begins_with("steps(");
}

} // namespace

Vector<ValueEditors::Span> ValueEditors::find(const String &p_property, const String &p_value) {
	Vector<Span> out;
	const String property = p_property.strip_edges().to_lower();
	auto add = [&](Kind p_kind, int p_begin, int p_end) {
		Span s;
		s.kind = p_kind;
		s.begin = p_begin;
		s.end = p_end;
		out.push_back(s);
	};
	// Angles: any `<number><angle unit>` word of the properties that take one, wherever it sits in a function.
	if (property == "rotate" || property == "transform" || property == "filter" || property == "backdrop-filter" || property == "offset-rotate" || property == "-webkit-filter") {
		const int n = p_value.length();
		int i = 0;
		while (i < n) {
			const char32_t prev = i > 0 ? p_value[i - 1] : char32_t(' ');
			if ((i == 0 || _is_space(prev) || prev == '(' || prev == ',' || prev == '/') && _starts_like_number(p_value.substr(i, 1))) {
				int j = i;
				while (j < n && !_is_space(p_value[j]) && p_value[j] != ')' && p_value[j] != ',' && p_value[j] != '/') {
					j++;
				}
				Angle a;
				if (parse_angle(p_value.substr(i, j - i), a)) {
					add(KIND_ANGLE, i, j);
				}
				i = j;
				continue;
			}
			i++;
		}
	}
	if (property == "box-shadow" || property == "text-shadow") {
		for (const Token &t : _items(p_value)) {
			Shadow s;
			if (parse_shadow(t.text, s)) {
				add(KIND_SHADOW, t.begin, t.end);
			}
		}
	}
	if (property == "filter" || property == "backdrop-filter" || property == "-webkit-filter") {
		for (const Token &t : _tokens(p_value, false)) {
			if (_is_function(t.text, "drop-shadow")) {
				const int open = t.begin + t.text.find_char('(') + 1;
				const String inner = _args_of(t.text);
				int b = open, e = t.end - 1;
				while (b < e && _is_space(p_value[b])) {
					b++;
				}
				while (e > b && _is_space(p_value[e - 1])) {
					e--;
				}
				Shadow s;
				if (parse_shadow(inner, s)) {
					add(KIND_SHADOW, b, e);
				}
			}
		}
	}
	if (property == "transition-timing-function" || property == "animation-timing-function") {
		for (const Token &t : _items(p_value)) {
			Easing e;
			if (parse_easing(t.text, e)) {
				add(KIND_EASING, t.begin, t.end);
			}
		}
	} else if (property == "transition" || property == "animation") {
		for (const Token &t : _tokens(p_value)) {
			Easing e;
			if (_is_timing_word(t.text) && parse_easing(t.text, e)) {
				add(KIND_EASING, t.begin, t.end);
			}
		}
	}
	if (property == "background" || property == "background-image" || property == "mask" || property == "mask-image" || property == "-webkit-mask-image" || property == "border-image" || property == "border-image-source" || property == "list-style-image") {
		for (const Token &t : _tokens(p_value)) {
			if (t.text.to_lower().contains("-gradient(")) {
				Gradient g;
				if (parse_gradient(t.text, g)) {
					add(KIND_GRADIENT, t.begin, t.end);
				}
			}
		}
	}
	// By position.
	for (int i = 1; i < out.size(); i++) {
		const Span moving = out[i];
		int j = i - 1;
		while (j >= 0 && out[j].begin > moving.begin) {
			out.write[j + 1] = out[j];
			j--;
		}
		out.write[j + 1] = moving;
	}
	return out;
}

String ValueEditors::replace(const String &p_value, const Span &p_span, const String &p_text) {
	return p_value.substr(0, p_span.begin) + p_text + p_value.substr(p_span.end);
}
